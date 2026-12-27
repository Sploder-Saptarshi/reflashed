// Gives each value of a method a wasm local. Values whose live ranges do not overlap share one: with one
// local for each, very large methods (FlasCC/CrossBridge code) went over V8's limit of 50,000 locals per
// function, and the browser rejected the module.
//
// LIR is SSA in program order, so a value lives from its definition to its last use, stretched over every
// loop it is live into, and over the setjmp resume point (to the end).
#include "method_compiler.h"

namespace {

// The backward jumps of a method: from the instruction at `from` to the label at `label` before it
class BackwardJumps {
  struct Jump {
    int32_t label, from;
  };

  Jump *jumps;
  uint32_t count, cap;
  // farthest[r * count + a]: the last `from` of the jumps [a, a + 2^r), once they are sorted
  int32_t *farthest;

  // the first jump, from `a` on, whose label is after `position`
  uint32_t firstAfter(uint32_t a, int32_t position) const {
    uint32_t b = count;
    while (a < b) {
      uint32_t m = (a + b) / 2;
      if (jumps[m].label <= position) {
        a = m + 1;
      } else {
        b = m;
      }
    }
    return a;
  }

public:
  BackwardJumps() : jumps(NULL), count(0), cap(0), farthest(NULL) {}

  ~BackwardJumps() {
    free(jumps);
    free(farthest);
  }

  bool none() const { return !count; }

  // Ignores a forward jump.
  void add(int32_t label, int32_t from) {
    if (label > from) {
      return;
    }
    if (count == cap) {
      cap = cap ? cap * 2 : 64;
      jumps = (Jump *)realloc(jumps, cap * sizeof(Jump));
    }
    Jump jump = {label, from};
    jumps[count++] = jump;
  }

  // Sorts the jumps by label; to be called once, after the last add().
  void sort() {
    for (uint32_t a = 1; a < count; a++) {
      Jump jump = jumps[a];
      uint32_t b = a;
      while (b > 0 && jumps[b - 1].label > jump.label) {
        jumps[b] = jumps[b - 1];
        b--;
      }
      jumps[b] = jump;
    }

    uint32_t levels = 1;
    while ((1u << levels) <= count) {
      levels++;
    }
    farthest = (int32_t *)malloc((size_t)levels * (count ? count : 1) * sizeof(int32_t));
    for (uint32_t a = 0; a < count; a++) {
      farthest[a] = jumps[a].from;
    }
    for (uint32_t r = 1; r < levels; r++) {
      const int32_t *half = farthest + (r - 1) * count;
      for (uint32_t a = 0; a + (1u << r) <= count; a++) {
        int32_t x = half[a], y = half[a + (1u << (r - 1))];
        farthest[r * count + a] = x > y ? x : y;
      }
    }
  }

  // The last jump back to a label in (defined, used]; -1: there is none
  int32_t last(int32_t defined, int32_t used) const {
    uint32_t lo = firstAfter(0, defined), hi = firstAfter(lo, used);
    if (lo >= hi) {
      return -1;
    }
    uint32_t r = 0;
    while ((2u << r) <= hi - lo) {
      r++;
    }
    int32_t x = farthest[r * count + lo], y = farthest[r * count + hi - (1u << r)];
    return x > y ? x : y;
  }
};

}  // namespace

bool MethodCompiler::needsLocal(uint32_t k) {
  LIns *i = ins[k];
  if ((int)k == setjmpPos || i->isImmAny()) {
    return false;
  }
  if (i->isop(LIR_allocp)) {
    return false;  // an address in the frame: get() computes it
  }
  if (uses[k] > 0) {
    return true;
  }
  return hasEffect(i) && !i->isCall();  // effectful non-calls (addjovi..) read their own result
}

// A jump back from j to a label at l <= j keeps a value defined before l and used at or after l alive until
// j.
void MethodCompiler::extendOverLoops(Numbers &last) {
  BackwardJumps jumps;
  for (uint32_t k = 0; k < nins; k++) {
    LIns *i = ins[k];
    switch (i->opcode()) {
    case LIR_j:
    case LIR_jt:
    case LIR_jf:
    case LIR_addjovi:
    case LIR_subjovi:
    case LIR_muljovi:
      if (i->getTarget()) {
        jumps.add(pos(i->getTarget()), (int32_t)k);
      }
      break;
    case LIR_jtbl:
      for (uint32_t t = 0; t < i->getTableSize(); t++) {
        if (i->getTarget(t)) {
          jumps.add(pos(i->getTarget(t)), (int32_t)k);
        }
      }
      break;
    default: break;
    }
  }
  // a longjmp can come from anywhere after the setjmp
  if (setjmpPos >= 0 && setjmpPos + 1 < (int)nins) {
    jumps.add(setjmpPos + 1, (int32_t)nins - 1);
  }
  if (jumps.none()) {
    return;
  }

  jumps.sort();
  for (uint32_t k = 0; k < nins; k++) {
    if (!needsLocal(k)) {
      continue;
    }
    // living longer can take it into more loops
    for (int32_t end; (end = jumps.last((int32_t)k, last[k])) > last[k];) {
      last[k] = end;
    }
  }
}

void MethodCompiler::assignLocals() {
  Numbers last(nins, 0);  // value -> position of its last use
  for (uint32_t k = 0; k < nins; k++) {
    last[k] = (int32_t)k;
    Operands operands(ins[k]);
    for (uint32_t a = 0; a < operands.count; a++) {
      last[pos(operands.at[a])] = (int32_t)k;
    }
  }
  extendOverLoops(last);

  // linear scan: a local is free again after the last position of its value
  Numbers slot(nins, -1);  // value -> slot number within its type
  Numbers head(nins, -1), nextEnd(nins, -1);  // chains of the values that end at a position
  Numbers freeI(nins, 0), freeD(nins, 0);
  uint32_t nfI = 0, nfD = 0;
  for (uint32_t k = 0; k < nins; k++) {
    if (k > 0) {
      for (int32_t v = head[k - 1]; v >= 0; v = nextEnd[v]) {
        if (ins[v]->isD()) {
          freeD[nfD++] = slot[v];
        } else {
          freeI[nfI++] = slot[v];
        }
      }
    }
    LIns *i = ins[k];
    if (i->isop(LIR_allocp) || !needsLocal(k)) {
      if (!i->isV() && !i->isImmAny() && !i->isI() && !i->isD()) {
        fail("64-bit or float LIR value");
      }
      continue;
    }
    if (i->isI()) {
      slot[k] = nfI ? freeI[--nfI] : (int32_t)nI32++;
    } else if (i->isD()) {
      slot[k] = nfD ? freeD[--nfD] : (int32_t)nF64++;
    } else {
      if (!i->isV()) {
        fail("64-bit or float LIR value");
      }
      continue;
    }
    int32_t e = last[k];
    nextEnd[k] = head[e];
    head[e] = (int32_t)k;
  }

  // A value's copy for the collector goes with its local, so those frame slots are shared as locals are.
  Numbers spill(nI32, -1);  // i32 slot number -> frame offset
  for (uint32_t k = 0; k < nins; k++) {
    if (spillOff[k] < 0) {
      continue;
    }
    if (slot[k] < 0) {
      spillOff[k] = (int32_t)frameSize;  // the setjmp's result, which has a local of its own
      frameSize += 4;
      continue;
    }
    if (spill[slot[k]] < 0) {
      spill[slot[k]] = (int32_t)frameSize;
      frameSize += 4;
    }
    spillOff[k] = spill[slot[k]];
  }

  loc.fill(nins, -1);
  firstI32 = L_FIXED_END;
  firstF64 = firstI32 + nI32;
  for (uint32_t k = 0; k < nins; k++) {
    if (slot[k] >= 0) {
      loc[k] = (int32_t)((ins[k]->isD() ? firstF64 : firstI32) + (uint32_t)slot[k]);
    }
  }
  if (setjmpPos >= 0) {
    loc[setjmpPos] = L_SJRES;
  }

  // V8 refuses functions with more than 50,000 locals: such a method stays with the interpreter
  if (firstF64 + nF64 > 49000) {
    fail("too many locals");
  }
}
