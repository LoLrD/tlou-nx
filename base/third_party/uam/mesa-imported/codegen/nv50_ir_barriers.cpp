#include "nv50_ir.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nv50_ir {

namespace {

typedef std::vector<std::vector<int> > Links;

class Table
{
public:
   explicit Table(size_t count) : width((count + 63) / 64), words(count * width) {}
   bool has(size_t row, size_t column) const { return words[row * width + column / 64] >> column % 64 & 1; }
   void add(size_t row, size_t column) { words[row * width + column / 64] |= 1ull << column % 64; }
   void fill(size_t row) { std::fill_n(&words[row * width], width, ~0ull); }
   bool narrow(size_t row, const std::vector<int> &others);

private:
   size_t width;
   std::vector<uint64_t> words;
};

bool
Table::narrow(size_t row, const std::vector<int> &others)
{
   bool changed = false;
   for (size_t w = 0; w < width; ++w) {
      uint64_t all = ~0ull;
      for (int other : others)
         all &= words[other * width + w];
      if (w == row / 64)
         all |= 1ull << row % 64;
      changed = changed || words[row * width + w] != all;
      words[row * width + w] = all;
   }
   return changed;
}

class Barriers
{
public:
   explicit Barriers(Function *);
   bool whole();

private:
   void number(Function *);
   void controls();
   void choices();
   void merges();
   void spread();
   bool mixes(const Instruction *) const;
   bool reads(const Instruction *) const;
   bool quiet(const Instruction *) const;
   bool calm(const Instruction *) const;
   bool parted(int fork) const;
   bool divided(int block) const;
   int open(int fork) const;
   int meeting(int fork) const;
   bool mend(int fork);
   void owners(int block, std::vector<bool> &seen) const;

   std::vector<BasicBlock *> blocks;
   std::unordered_map<const BasicBlock *, int> numbers;
   Links next, prev, owner, choice, merge;
   std::unordered_set<const Value *> mixed;
   Table before;
   bool paints;
};

bool waits(const Instruction *i) { return i->op == OP_BAR && i->subOp == NV50_IR_SUBOP_BAR_SYNC; }
bool stores(const Instruction *i, DataFile file) { return (i->op == OP_STORE || i->op == OP_ATOM) && i->src(0).getFile() == file; }

int
place(Value *value, int depth = 0)
{
   const Instruction *i = value && value->asLValue() ? value->getInsn() : NULL;
   if (!i || depth > 8 || (i->op != OP_ADD && i->op != OP_MOV && i->op != OP_LOAD && i->op != OP_AND))
      return -1;
   for (int s = 0; i->srcExists(s); ++s)
      if (i->src(s).getFile() == FILE_MEMORY_CONST && typeSizeof(i->dType) == 8)
         return i->getSrc(s)->reg.fileIndex << 16 | i->getSrc(s)->reg.data.offset;
   for (int s = 0; i->srcExists(s); ++s) {
      const int found = i->getSrc(s)->reg.size == 8 ? place(i->getSrc(s), depth + 1) : -1;
      if (found >= 0)
         return found;
   }
   return -1;
}

int buffer(const Instruction *i) { return i->src(0).isIndirect(0) ? place(i->getIndirect(0, 0)) : -1; }

bool
touches(const Instruction *i, int wanted)
{
   if (!stores(i, FILE_MEMORY_GLOBAL))
      return false;
   const int own = buffer(i);
   return own < 0 || wanted < 0 || own == wanted;
}

bool
holds(const BasicBlock *bb)
{
   for (const Instruction *i = bb->getFirst(); i; i = i->next)
      if (waits(i))
         return true;
   return false;
}

Table
passed(const Links &from)
{
   Table table(from.size());
   for (size_t k = 0; k < from.size(); ++k)
      if (from[k].empty())
         table.add(k, k);
      else
         table.fill(k);
   for (bool changed = true; changed;) {
      changed = false;
      for (size_t k = 0; k < from.size(); ++k)
         if (!from[k].empty() && table.narrow(k, from[k]))
            changed = true;
   }
   return table;
}

Barriers::Barriers(Function *func) : before(0), paints(false)
{
   number(func);
   before = passed(prev);
   controls();
   choices();
   merges();
   spread();
}

void
Barriers::number(Function *func)
{
   for (ArrayList::Iterator it = func->allBBlocks.iterator(); !it.end(); it.next()) {
      BasicBlock *bb = reinterpret_cast<BasicBlock *>(it.get());
      if (bb != BasicBlock::get(func->cfg.getRoot()) && !bb->cfg.incidentCount())
         continue;
      numbers[bb] = int(blocks.size());
      blocks.push_back(bb);
   }
   next.resize(blocks.size());
   prev.resize(blocks.size());
   for (size_t k = 0; k < blocks.size(); ++k) {
      for (Graph::EdgeIterator ei = blocks[k]->cfg.outgoing(); !ei.end(); ei.next()) {
         const int to = numbers.at(BasicBlock::get(ei.getNode()));
         next[k].push_back(to);
         prev[to].push_back(int(k));
      }
      for (const Instruction *i = blocks[k]->getFirst(); i; i = i->next)
         paints = paints || i->op == OP_SUSTB || i->op == OP_SUSTP || i->op == OP_SUREDB || i->op == OP_SUREDP;
   }
}

void
Barriers::controls()
{
   const Table after = passed(next);
   owner.resize(blocks.size());
   for (size_t fork = 0; fork < blocks.size(); ++fork) {
      if (next[fork].size() < 2)
         continue;
      for (size_t b = 0; b < blocks.size(); ++b) {
         if (after.has(fork, b) && b != fork)
            continue;
         for (int to : next[fork])
            if (after.has(to, b)) {
               owner[b].push_back(int(fork));
               break;
            }
      }
   }
}

void
Barriers::owners(int block, std::vector<bool> &seen) const
{
   for (int fork : owner[block]) {
      if (seen[fork])
         continue;
      seen[fork] = true;
      owners(fork, seen);
   }
}

void
Barriers::choices()
{
   choice.resize(blocks.size());
   for (size_t b = 0; b < blocks.size(); ++b) {
      if (prev[b].size() < 2)
         continue;
      int top = -1;
      for (size_t k = 0; k < blocks.size(); ++k)
         if (k != b && before.has(b, k) && (top < 0 || before.has(k, top)))
            top = int(k);
      std::vector<bool> seen(blocks.size(), false);
      for (int from : prev[b]) {
         if (next[from].size() > 1)
            seen[from] = true;
         owners(from, seen);
      }
      for (size_t fork = 0; fork < blocks.size(); ++fork)
         if (seen[fork] && (top < 0 || before.has(fork, top)))
            choice[b].push_back(int(fork));
   }
}

void
Barriers::merges()
{
   merge.resize(blocks.size());
   for (size_t from = 0; from < blocks.size(); ++from)
      for (const Instruction *i = blocks[from]->getFirst(); i; i = i->next) {
         if (i->op != OP_JOINAT && i->op != OP_PREBREAK && i->op != OP_PRECONT)
            continue;
         const int to = numbers.at(i->asFlow()->target.bb);
         for (size_t fork = 0; fork < blocks.size(); ++fork)
            if (next[fork].size() > 1 && before.has(fork, from))
               merge[fork].push_back(to);
      }
}

bool
Barriers::parted(int fork) const
{
   for (const Instruction *i = blocks[fork]->getExit(); i && i->asFlow(); i = i->prev)
      if (i->isPredicated())
         return mixed.count(i->getPredicate()) != 0;
   return true;
}

bool
Barriers::divided(int block) const
{
   for (int fork : choice[block])
      if (parted(fork))
         return true;
   return false;
}

bool
Barriers::quiet(const Instruction *load) const
{
   for (const Instruction *i = load->prev; !i || !waits(i); i = i->prev)
      if (!i || stores(i, FILE_MEMORY_SHARED))
         return false;
   for (const Instruction *i = load->next; !i || !waits(i); i = i->next)
      if (!i || stores(i, FILE_MEMORY_SHARED))
         return false;
   return true;
}

bool
Barriers::calm(const Instruction *load) const
{
   const int wanted = buffer(load);
   for (int way = 0; way < 2; ++way) {
      const Links &links = way ? prev : next;
      std::vector<bool> seen(blocks.size(), false);
      std::vector<int> work;
      const Instruction *i = way ? load->prev : load->next;
      for (int b = numbers.at(load->bb);;) {
         while (i && !waits(i)) {
            if (touches(i, wanted))
               return false;
            i = way ? i->prev : i->next;
         }
         if (!i)
            work.insert(work.end(), links[b].begin(), links[b].end());
         while (!work.empty() && seen[work.back()])
            work.pop_back();
         if (work.empty())
            break;
         b = work.back();
         work.pop_back();
         seen[b] = true;
         i = way ? blocks[b]->getExit() : blocks[b]->getFirst();
      }
   }
   return true;
}

bool
Barriers::reads(const Instruction *i) const
{
   for (int s = 0; i->srcExists(s); ++s) {
      if (mixed.count(i->getSrc(s)))
         return true;
      for (int d = 0; d < 2; ++d)
         if (i->src(s).isIndirect(d) && mixed.count(i->getIndirect(s, d)))
            return true;
   }
   return false;
}

bool
Barriers::mixes(const Instruction *i) const
{
   if (reads(i) || (i->isPredicated() && mixed.count(i->getPredicate())))
      return true;
   switch (i->op) {
   case OP_RDSV: {
      const SVSemantic sv = i->getSrc(0)->reg.data.sv.sv;
      return sv != SV_CTAID && sv != SV_NTID && sv != SV_NCTAID && sv != SV_GRIDID;
   }
   case OP_LOAD:
      if (i->src(0).getFile() == FILE_MEMORY_SHARED)
         return !quiet(i);
      if (i->src(0).getFile() == FILE_MEMORY_GLOBAL)
         return !calm(i);
      return i->src(0).getFile() != FILE_MEMORY_CONST;
   case OP_PHI:
      return divided(numbers.at(i->bb));
   case OP_SULDB:
   case OP_SULDP:
      return paints;
   case OP_VOTE:
   case OP_SHFL:
   case OP_ATOM:
   case OP_SUREDB:
   case OP_SUREDP:
   case OP_QUADOP:
   case OP_DFDX:
   case OP_DFDY:
   case OP_PIXLD:
   case OP_CALL:
      return true;
   default:
      return false;
   }
}

void
Barriers::spread()
{
   for (bool changed = true; changed;) {
      changed = false;
      for (BasicBlock *bb : blocks)
         for (const Instruction *i = bb->getFirst(); i; i = i->next) {
            if (!i->defExists(0) || mixed.count(i->getDef(0)) || !mixes(i))
               continue;
            for (int d = 0; i->defExists(d); ++d)
               mixed.insert(i->getDef(d));
            changed = true;
         }
   }
}

int
Barriers::open(int fork) const
{
   std::vector<bool> seen(blocks.size(), false);
   for (int to : merge[fork])
      seen[to] = true;
   std::vector<int> work(next[fork]);
   while (!work.empty()) {
      const int b = work.back();
      work.pop_back();
      if (seen[b])
         continue;
      seen[b] = true;
      if (holds(blocks[b]))
         return b;
      work.insert(work.end(), next[b].begin(), next[b].end());
   }
   return -1;
}

int
Barriers::meeting(int fork) const
{
   for (size_t b = 0; b < blocks.size(); ++b) {
      if (int(b) == fork || prev[b].size() < 2 || !before.has(b, fork))
         continue;
      bool own = true;
      for (size_t other = 0; own && other < blocks.size(); ++other)
         own = int(other) == fork || other == b || !before.has(b, other) || before.has(fork, other);
      if (own)
         return int(b);
   }
   return -1;
}

bool
Barriers::mend(int fork)
{
   const int to = meeting(fork);
   if (to < 0 || blocks[fork]->joinAt || (blocks[to]->getEntry() && blocks[to]->getEntry()->op == OP_JOIN))
      return false;
   Function *func = blocks[fork]->getFunction();
   FlowInstruction *join = new_FlowInstruction(func, OP_JOIN, NULL);
   join->fixed = 1;
   blocks[to]->insertHead(join);
   blocks[fork]->joinAt = new_FlowInstruction(func, OP_JOINAT, blocks[to]);
   blocks[fork]->insertBefore(blocks[fork]->getExit(), blocks[fork]->joinAt);
   for (size_t inner = 0; inner < blocks.size(); ++inner)
      if (next[inner].size() > 1 && before.has(inner, fork))
         merge[inner].push_back(to);
   return open(fork) < 0;
}

bool
Barriers::whole()
{
   bool any = false;
   for (size_t b = 0; b < blocks.size(); ++b) {
      if (!holds(blocks[b]))
         continue;
      any = true;
      std::vector<bool> seen(blocks.size(), false);
      owners(int(b), seen);
      for (size_t fork = 0; fork < blocks.size(); ++fork)
         if (seen[fork] && parted(int(fork))) {
            ERROR("barrier() in BB:%i waits for threads the branch in BB:%i may send elsewhere\n", blocks[b]->getId(), blocks[fork]->getId());
            return false;
         }
   }
   for (size_t fork = 0; any && fork < blocks.size(); ++fork) {
      if (next[fork].size() < 2 || !parted(int(fork)))
         continue;
      const int b = open(int(fork));
      if (b >= 0 && !mend(int(fork))) {
         ERROR("barrier() in BB:%i comes before the threads the branch in BB:%i parted meet again\n", blocks[b]->getId(), blocks[fork]->getId());
         return false;
      }
   }
   return true;
}

}

bool
barriersWhole(Program *prog)
{
   if (prog->getType() != Program::TYPE_COMPUTE)
      return true;
   for (ArrayList::Iterator it = prog->allFuncs.iterator(); !it.end(); it.next()) {
      Function *func = reinterpret_cast<Function *>(it.get());
      bool any = false;
      for (ArrayList::Iterator bi = func->allBBlocks.iterator(); !bi.end(); bi.next())
         any = any || holds(reinterpret_cast<BasicBlock *>(bi.get()));
      if (any && !Barriers(func).whole())
         return false;
   }
   return true;
}

}
