#ifndef __NV50_IR_WAITS_H__
#define __NV50_IR_WAITS_H__

#include <stdint.h>
#include <unordered_map>

namespace nv50_ir {

class Function;
class Instruction;
class TargetGM107;

struct Waits
{
   int written, read;
   unsigned wanted;
};

typedef std::unordered_map<const Instruction *, Waits> WaitPlan;

void planWaits(Function *, const TargetGM107 *, WaitPlan &);
double costOfWaits(Function *, const TargetGM107 *);

}

#endif
