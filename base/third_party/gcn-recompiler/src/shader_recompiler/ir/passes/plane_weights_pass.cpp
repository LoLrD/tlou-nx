// SPDX-FileCopyrightText: Copyright 2026 PS4Recomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <optional>
#include <vector>
#include "shader_recompiler/ir/basic_block.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/passes/ir_passes.h"
#include "shader_recompiler/ir/program.h"

namespace Shader::Optimization {
namespace {

constexpr float EXP2_OF_E = 1.44269502162933349609375f;
constexpr float HALF_A_PIXEL = 0.5f;
constexpr float DEPTH_NOISE = 0.002f;
constexpr size_t CELLS = 4;

IR::Inst* Find(const IR::Value& value, IR::Opcode opcode) {
    IR::Inst* const inst = value.TryInst();
    return inst && inst->GetOpcode() == opcode ? inst : nullptr;
}

bool IsNumber(const IR::Value& value, float number) {
    return value.IsImmediate() && value.Type() == IR::Type::F32 && value.F32() == number;
}

struct Pair {
    IR::Value known, other;
};

template <typename Known>
std::optional<Pair> Split(const IR::Value& value, IR::Opcode opcode, Known&& known) {
    const IR::Inst* const inst = Find(value, opcode);
    if (!inst) {
        return std::nullopt;
    }
    for (const size_t side : {0, 1}) {
        if (known(inst->Arg(side))) {
            return Pair{inst->Arg(side), inst->Arg(side ^ 1)};
        }
    }
    return std::nullopt;
}

struct Cell {
    IR::Block* block{};
    IR::Block::iterator weight;
    IR::Inst* difference{};
    IR::Value stored, scale, bias, depth, picture, u, v;
};

std::optional<Cell> CellOf(IR::Block* block, IR::Block::iterator weight) {
    const auto is = [](IR::Opcode opcode) {
        return [opcode](const IR::Value& value) { return Find(value, opcode) != nullptr; };
    };
    const auto power = Split(weight->Arg(0), IR::Opcode::FPMul32,
                             [](const IR::Value& value) { return IsNumber(value, EXP2_OF_E); });
    const auto square =
        power ? Split(power->other, IR::Opcode::FPMul32, is(IR::Opcode::FPNeg32)) : std::nullopt;
    if (!square || square->known.Inst()->Arg(0) != square->other) {
        return std::nullopt;
    }
    const auto sharp = Split(square->other, IR::Opcode::FPMul32, is(IR::Opcode::FPAdd32));
    const auto difference =
        sharp ? Split(sharp->known, IR::Opcode::FPAdd32, is(IR::Opcode::FPMul32)) : std::nullopt;
    const auto linear = difference
                            ? Split(difference->known, IR::Opcode::FPMul32, is(IR::Opcode::FPRecip32))
                            : std::nullopt;
    const IR::Inst* const scale = linear ? Find(linear->other, IR::Opcode::FPNeg32) : nullptr;
    const IR::Inst* const shifted =
        scale ? Find(linear->known.Inst()->Arg(0), IR::Opcode::FPSub32) : nullptr;
    const IR::Inst* const depth =
        scale ? Find(difference->other, IR::Opcode::GetAttribute) : nullptr;
    const IR::Inst* const first =
        shifted ? Find(shifted->Arg(0), IR::Opcode::CompositeExtractF32x4) : nullptr;
    const IR::Inst* const sample =
        first ? Find(first->Arg(0), IR::Opcode::ImageSampleImplicitLod) : nullptr;
    const IR::Inst* const place =
        sample ? Find(sample->Arg(1), IR::Opcode::CompositeConstructF32x2) : nullptr;
    if (!depth || !place) {
        return std::nullopt;
    }
    return Cell{.block = block,
                .weight = weight,
                .difference = square->other.Inst(),
                .stored = shifted->Arg(0),
                .scale = scale->Arg(0),
                .bias = shifted->Arg(1),
                .depth = difference->other,
                .picture = sample->Arg(0),
                .u = place->Arg(0),
                .v = place->Arg(1)};
}

struct Axis {
    IR::Value near, far, cells, pixel, offset;
};

std::optional<Axis> AxisOf(const IR::Value& a, const IR::Value& b) {
    for (const auto& [near, far] : {Pair{a, b}, Pair{b, a}}) {
        const auto step = Split(far, IR::Opcode::FPAdd32,
                                [&](const IR::Value& value) { return value == near; });
        const IR::Inst* const inside = Find(near, IR::Opcode::FPSaturate32);
        const auto number = [](const IR::Value& value) { return value.IsImmediate(); };
        const auto whole = step && inside
                               ? Split(inside->Arg(0), IR::Opcode::FPMul32, number)
                               : std::nullopt;
        const auto moved = whole ? Split(whole->other, IR::Opcode::FPAdd32,
                                         [](const IR::Value& value) {
                                             return Find(value, IR::Opcode::FPFloor32) != nullptr;
                                         })
                                 : std::nullopt;
        const IR::Inst* const back =
            moved ? Find(moved->known.Inst()->Arg(0), IR::Opcode::FPAdd32) : nullptr;
        if (!back || !step->other.IsImmediate()) {
            continue;
        }
        for (const size_t side : {0, 1}) {
            const auto grid = Split(back->Arg(side), IR::Opcode::FPMul32, number);
            const IR::Inst* const offset = Find(back->Arg(side ^ 1), IR::Opcode::FPNeg32);
            if (grid && offset && offset->Arg(0) == moved->other) {
                return Axis{near, far, grid->known, grid->other, moved->other};
            }
        }
    }
    return std::nullopt;
}

bool SameSurface(const Cell& a, const Cell& b) {
    const auto same = [](const IR::Value& x, const IR::Value& y) {
        if (x == y) {
            return true;
        }
        const IR::Inst* const p = x.TryInst();
        const IR::Inst* const q = y.TryInst();
        if (!p || !q || p->GetOpcode() != q->GetOpcode() ||
            p->GetOpcode() != IR::Opcode::GetAttribute) {
            return false;
        }
        return p->Arg(0) == q->Arg(0) && p->Arg(1) == q->Arg(1) && p->Arg(2) == q->Arg(2);
    };
    return a.block == b.block && a.scale == b.scale && a.bias == b.bias &&
           a.picture == b.picture && same(a.depth, b.depth);
}

void WeighByPlane(IR::Program& program, const std::array<Cell, CELLS>& cells, const Axis& across,
                  const Axis& down, float step) {
    const Cell& any = cells[0];
    IR::Block* const block = any.block;
    IR::Block* const start = program.blocks.front();
    const IR::Inst* const depth = any.depth.Inst();
    IR::IREmitter first{*start, std::ranges::find_if_not(*start, [](const IR::Inst& inst) {
                            return inst.GetOpcode() == IR::Opcode::Prologue;
                        })};
    const IR::F32 near{first.FPRecip(first.GetAttribute(depth->Arg(0).Attribute(),
                                                        depth->Arg(1).U32(), depth->Arg(2).U32()))};
    const IR::F32 slope_x{first.FPDerivativeX(near)};
    const IR::F32 slope_y{first.FPDerivativeY(near)};

    const auto earliest = std::ranges::find_if(*block, [&](const IR::Inst& inst) {
        return std::ranges::any_of(cells, [&](const Cell& cell) { return cell.difference == &inst; });
    });
    IR::IREmitter ir{*block, earliest};
    const auto number = [&](float value) { return ir.Imm32(value); };
    const IR::F32 scale{any.scale};
    const IR::F32 cell_x{ir.FPMul(slope_x, number(step))};
    const IR::F32 cell_y{ir.FPMul(slope_y, number(step))};
    const IR::F32 steepness{ir.FPAdd(ir.FPAbs(cell_x), ir.FPAbs(cell_y))};
    const IR::F32 allowed{ir.FPAdd(ir.FPMul(steepness, number(HALF_A_PIXEL / step)),
                                   ir.FPMul(near, number(DEPTH_NOISE)))};
    const IR::F32 sharp{ir.FPRecip(ir.FPMul(scale, allowed))};
    const IR::F32 whole{ir.FPMul(scale, sharp)};
    const IR::F32 by_x{ir.FPMul(cell_x, whole)};
    const IR::F32 by_y{ir.FPMul(cell_y, whole)};
    const auto inside = [&](const Axis& axis) {
        const IR::F32 early{ir.FPSub(IR::F32{axis.offset}, number(HALF_A_PIXEL / step))};
        return ir.FPAdd(
            ir.FPMul(IR::F32{axis.cells}, ir.FPSub(IR::F32{axis.pixel}, IR::F32{axis.near})), early);
    };
    const IR::F32 here{ir.FPAdd(ir.FPMul(IR::F32{any.bias}, sharp), ir.FPMul(near, whole))};
    const IR::F32 corner{ir.FPSub(ir.FPSub(here, ir.FPMul(by_x, inside(across))),
                                  ir.FPMul(by_y, inside(down)))};
    const IR::F32 right{ir.FPAdd(corner, by_x)};
    const std::array<std::array<IR::F32, 2>, 2> planes{
        {{corner, IR::F32{ir.FPAdd(corner, by_y)}}, {right, IR::F32{ir.FPAdd(right, by_y)}}}};
    for (const Cell& cell : cells) {
        IR::IREmitter at{*block, cell.weight};
        const IR::F32 plane{planes[cell.u == across.far][cell.v == down.far]};
        const IR::F32 away{at.FPSub(at.FPMul(IR::F32{cell.stored}, sharp), plane)};
        cell.weight->ReplaceUsesWith(
            at.FPRecip(at.FPAdd(at.FPMul(away, away), at.Imm32(1.0f))));
    }
}

} // namespace

void PlaneWeightsPass(IR::Program& program, u32 grid_step) {
    std::vector<Cell> cells;
    for (IR::Block* const block : program.blocks) {
        for (auto inst = block->begin(); inst != block->end(); ++inst) {
            if (inst->GetOpcode() != IR::Opcode::FPExp2) {
                continue;
            }
            if (const auto cell = CellOf(block, inst)) {
                cells.push_back(*cell);
            }
        }
    }
    for (size_t at = 0; at + CELLS <= cells.size();) {
        std::array<Cell, CELLS> four;
        std::copy_n(cells.begin() + at, CELLS, four.begin());
        const auto differs = [&](IR::Value Cell::*place) {
            const auto other = std::ranges::find_if(
                four, [&](const Cell& cell) { return cell.*place != four[0].*place; });
            return other == four.end() ? std::nullopt : AxisOf(four[0].*place, *other.*place);
        };
        const auto across = differs(&Cell::u);
        const auto down = differs(&Cell::v);
        u32 corners = 0;
        if (across && down) {
            for (const Cell& cell : four) {
                const bool known = (cell.u == across->near || cell.u == across->far) &&
                                   (cell.v == down->near || cell.v == down->far) &&
                                   SameSurface(four[0], cell);
                corners |= known ? 1u << ((cell.u == across->far) * 2 + (cell.v == down->far)) : 0;
            }
        }
        if (corners != 15) {
            ++at;
            continue;
        }
        WeighByPlane(program, four, *across, *down, static_cast<float>(grid_step));
        at += CELLS;
    }
}

} // namespace Shader::Optimization
