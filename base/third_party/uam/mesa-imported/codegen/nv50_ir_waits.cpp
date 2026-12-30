#include "nv50_ir_waits.h"

#include "nv50_ir.h"
#include "nv50_ir_target_gm107.h"

#include <algorithm>
#include <bitset>
#include <climits>
#include <vector>

namespace nv50_ir {

namespace {

enum { COUNTERS = 6, ALL = 63, NONE = 7, GPRS = 256, NO_GPR = 255, PREDICATES = 8, NO_PREDICATE = 7, FLAGS_AT = GPRS + PREDICATES, PLACES = FLAGS_AT + 1 };
enum { FETCH_CLOCKS = 100, LOAD_CLOCKS = 80, SLOW_CLOCKS = 12, RELEASE_CLOCKS = 10, LOOP_WEIGHT = 8, DEEPEST = 4, MOST_HELD = 40 };

typedef std::bitset<PLACES> Places;

void
placeValue(const Value *value, Places &out)
{
   const Value *v = value->rep();
   const int at = v->reg.data.id;
   switch (v->reg.file) {
   case FILE_GPR:
      for (int k = at; at >= 0 && k < at + std::max<int>(1, (v->reg.size + 3) / 4) && k < NO_GPR; ++k)
         out.set(k);
      break;
   case FILE_PREDICATE:
      if (at >= 0 && at < NO_PREDICATE)
         out.set(GPRS + at);
      break;
   case FILE_FLAGS:
      out.set(FLAGS_AT);
      break;
   default:
      break;
   }
}

Places
readBy(const Instruction *insn)
{
   Places places;
   for (int s = 0; insn->srcExists(s); ++s)
      placeValue(insn->getSrc(s), places);
   return places;
}

Places
writtenBy(const Instruction *insn)
{
   Places places;
   for (int d = 0; insn->defExists(d); ++d)
      placeValue(insn->getDef(d), places);
   return places;
}

bool
holdsGpr(const Places &places)
{
   for (int k = 0; k < NO_GPR; ++k)
      if (places.test(k))
         return true;
   return false;
}

bool
stopsAll(const Instruction *insn)
{
   switch (insn->op) {
   case OP_BAR:
   case OP_MEMBAR:
   case OP_CALL:
   case OP_RET:
   case OP_EMIT:
   case OP_RESTART:
      return true;
   default:
      return false;
   }
}

int
clocksOf(const Instruction *insn, const TargetGM107 *targ)
{
   switch (targ->getOpClass(insn->op)) {
   case OPCLASS_TEXTURE:
   case OPCLASS_SURFACE:
      return FETCH_CLOCKS;
   case OPCLASS_LOAD:
   case OPCLASS_STORE:
   case OPCLASS_ATOMIC:
      return LOAD_CLOCKS;
   default:
      return SLOW_CLOCKS;
   }
}

struct Counter
{
   Places written, read;
   int done, held;
   bool busy;

   Counter() : done(0), held(0), busy(false) {}
   void hold(const Places &defs, const Places &srcs, int at)
   {
      ++held;
      written |= defs;
      read |= srcs;
      done = busy ? std::max(done, at) : at;
      busy = true;
   }
};

struct State
{
   Counter counters[COUNTERS];
   bool unknown;

   State() : unknown(false) {}
   void join(const State &other)
   {
      unknown = unknown || other.unknown;
      for (int k = 0; k < COUNTERS; ++k)
         if (other.counters[k].busy) {
            const int held = std::max(counters[k].held, other.counters[k].held);
            counters[k].hold(other.counters[k].written, other.counters[k].read, other.counters[k].done);
            counters[k].held = held;
         }
   }
   void shift(int clocks)
   {
      for (int k = 0; k < COUNTERS; ++k)
         counters[k].done = std::max(0, counters[k].done - clocks);
   }
};

class Planner
{
public:
   Planner(Function *func, const TargetGM107 *targ, WaitPlan &plan) : func(func), targ(targ), plan(plan) {}
   void run();

private:
   State enter(int block) const;
   void walk(BasicBlock *, State &);
   unsigned overdue(const Instruction *, const State &, const Places &defs, const Places &srcs) const;
   bool sourcesGoFirst(const Instruction *, const Places &defs, const Places &srcs) const;
   int take(State &, int now, int done, int apart, unsigned &wanted) const;

   Function *func;
   const TargetGM107 *targ;
   WaitPlan &plan;
   std::unordered_map<const BasicBlock *, State> left;
};

static bool
fallsThrough(const BasicBlock *bb)
{
   const Instruction *last = bb->getExit();
   if (!last || last->predSrc >= 0)
      return true;
   switch (last->op) {
   case OP_BRA:
   case OP_JOIN:
   case OP_BREAK:
   case OP_CONT:
   case OP_EXIT:
   case OP_RET:
      return false;
   default:
      return true;
   }
}

State
Planner::enter(int block) const
{
   State state;
   BasicBlock *bb = func->bbArray[block];
   if (block > 0 && fallsThrough(func->bbArray[block - 1]))
      state.join(left.at(func->bbArray[block - 1]));
   for (Graph::EdgeIterator ei = bb->cfg.incident(); !ei.end(); ei.next()) {
      std::unordered_map<const BasicBlock *, State>::const_iterator from = left.find(BasicBlock::get(ei.getNode()));
      if (from == left.end())
         state.unknown = true;
      else
         state.join(from->second);
   }
   return state;
}

unsigned
Planner::overdue(const Instruction *insn, const State &state, const Places &defs, const Places &srcs) const
{
   if (state.unknown)
      return ALL;
   unsigned wanted = 0;
   for (int k = 0; k < COUNTERS; ++k) {
      const Counter &counter = state.counters[k];
      const bool last = stopsAll(insn) || (insn->op == OP_EXIT && counter.written.any());
      if (counter.busy && (last || (counter.written & (defs | srcs)).any() || (counter.read & defs).any()))
         wanted |= 1u << k;
   }
   return wanted;
}

bool
Planner::sourcesGoFirst(const Instruction *insn, const Places &defs, const Places &srcs) const
{
   for (const Instruction *next = insn->next; next; next = next->next) {
      const Places later = writtenBy(next);
      if (((readBy(next) | later) & defs).any())
         return false;
      if ((later & srcs).any())
         return true;
   }
   return false;
}

int
Planner::take(State &state, int now, int done, int apart, unsigned &wanted) const
{
   int best = -1, price = 0;
   bool shares = false;
   for (int k = 0; k < COUNTERS; ++k) {
      const Counter &counter = state.counters[k];
      if (k == apart)
         continue;
      if (!counter.busy)
         return k;
      const int waits = std::max(0, counter.done - now);
      const int joins = counter.held < MOST_HELD ? std::abs(counter.done - done) : INT_MAX;
      if (best < 0 || std::min(waits, joins) < price)
         best = k, price = std::min(waits, joins), shares = joins <= waits;
   }
   if (!shares) {
      wanted |= 1u << best;
      state.counters[best] = Counter();
   }
   return best;
}

void
Planner::walk(BasicBlock *bb, State &state)
{
   int now = 0;
   for (Instruction *insn = bb->getEntry(); insn; insn = insn->next) {
      const Places defs = writtenBy(insn), srcs = readBy(insn);
      Waits waits = {NONE, NONE, overdue(insn, state, defs, srcs)};
      state.unknown = false;
      for (int k = 0; k < COUNTERS; ++k)
         if (waits.wanted >> k & 1) {
            now = std::max(now, state.counters[k].done);
            state.counters[k] = Counter();
         }
      if (targ->isBarrierRequired(insn)) {
         const Places kept = srcs & ~defs;
         const bool writes = defs.any(), apart = holdsGpr(kept) && (!writes || sourcesGoFirst(insn, defs, kept));
         if (writes) {
            waits.written = take(state, now, now + clocksOf(insn, targ), NONE, waits.wanted);
            state.counters[waits.written].hold(defs, apart ? Places() : kept, now + clocksOf(insn, targ));
         }
         if (apart) {
            waits.read = take(state, now, now + RELEASE_CLOCKS, waits.written, waits.wanted);
            state.counters[waits.read].hold(Places(), kept, now + RELEASE_CLOCKS);
         }
      }
      plan[insn] = waits;
      ++now;
   }
   state.shift(now);
}

void
Planner::run()
{
   for (int b = 0; b < func->bbCount; ++b) {
      State state = enter(b);
      walk(func->bbArray[b], state);
      left[func->bbArray[b]] = state;
   }
}

}

void
planWaits(Function *func, const TargetGM107 *targ, WaitPlan &plan)
{
   Planner(func, targ, plan).run();
}

static std::vector<double>
weightsOf(Function *func)
{
   std::unordered_map<const BasicBlock *, int> places;
   std::vector<double> weights(func->bbCount, 1.0);
   std::vector<int> depths(func->bbCount, 0);
   for (int b = 0; b < func->bbCount; ++b)
      places[func->bbArray[b]] = b;
   for (int b = 0; b < func->bbCount; ++b)
      for (Graph::EdgeIterator ei = func->bbArray[b]->cfg.outgoing(); !ei.end(); ei.next())
         for (int k = places[BasicBlock::get(ei.getNode())]; ei.getType() == Graph::Edge::BACK && k <= b; ++k)
            if (depths[k]++ < DEEPEST)
               weights[k] *= LOOP_WEIGHT;
   return weights;
}

double
costOfWaits(Function *func, const TargetGM107 *targ)
{
   const std::vector<double> weights = weightsOf(func);
   std::unordered_map<const BasicBlock *, std::vector<int> > left;
   double sum = 0;
   for (int b = 0; b < func->bbCount; ++b) {
      BasicBlock *bb = func->bbArray[b];
      std::vector<int> done(COUNTERS, 0);
      for (Graph::EdgeIterator ei = bb->cfg.incident(); !ei.end(); ei.next()) {
         std::unordered_map<const BasicBlock *, std::vector<int> >::const_iterator from = left.find(BasicBlock::get(ei.getNode()));
         for (int k = 0; from != left.end() && k < COUNTERS; ++k)
            done[k] = std::max(done[k], from->second[k]);
      }
      int now = 0;
      for (const Instruction *insn = bb->getEntry(); insn; insn = insn->next) {
         const int written = insn->sched >> 5 & 7, read = insn->sched >> 8 & 7;
         for (int k = 0; k < COUNTERS; ++k)
            if (insn->sched >> (11 + k) & 1)
               now = std::max(now, done[k]);
         if (written != NONE)
            done[written] = std::max(done[written], now + clocksOf(insn, targ));
         if (read != NONE)
            done[read] = std::max(done[read], now + (int)RELEASE_CLOCKS);
         now += insn->sched & 15;
      }
      for (int k = 0; k < COUNTERS; ++k)
         done[k] = std::max(0, done[k] - now);
      left[bb] = done;
      sum += weights[b] * now;
   }
   return sum;
}

}
