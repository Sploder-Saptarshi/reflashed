// What has to be known of a method before its code can be written: its blocks, its frame, and which values
// are used.
#include "method-compiler.h"

bool MethodCompiler::analyse(Fragment *frag) {
  readInstructions(frag);
  survey();
  numberBlocks();
  spillForCollector();
  assignLocals();
  findVariables();
  orderBlocks();
  return ok;
}

// The instructions in program order; LirReader goes backwards.
void MethodCompiler::readInstructions(Fragment *frag) {
  uint32_t cap = 1024;
  ins = (LIns **)malloc(cap * sizeof(LIns *));
  LirReader rd(frag->lastIns);
  for (LIns *i = rd.read(); !i->isop(LIR_start); i = rd.read()) {
    if (nins == cap) {
      cap *= 2;
      ins = (LIns **)realloc(ins, cap * sizeof(LIns *));
    }
    ins[nins++] = i;
  }
  for (uint32_t a = 0, b = nins ? nins - 1 : 0; a < b; a++, b--) {
    LIns *t = ins[a];
    ins[a] = ins[b];
    ins[b] = t;
  }

  for (uint32_t k = 0; k < nins; k++) {
    idx.put(ins[k], (int32_t)k);
  }
  reflashed_jit_wstats[1] += nins;
}

// Counts the uses of each value, gives each LIR_allocp its place in the frame, and finds the setjmp and the
// type of the result.
void MethodCompiler::survey() {
  uses.fill(nins, 0);
  allocOff.fill(nins, -1);
  for (uint32_t k = 0; k < nins; k++) {
    LIns *i = ins[k];
    Operands operands(i);
    for (uint32_t a = 0; a < operands.count; a++) {
      uses[pos(operands.at[a])]++;
    }

    if (isSetjmp(i)) {
      if (setjmpPos >= 0) {
        fail("two setjmps");
      }
      setjmpPos = (int)k;
    }

    switch (i->opcode()) {
    case LIR_allocp:
      allocOff[k] = (int32_t)frameSize;
      frameSize += (uint32_t)((i->size() + 7) & ~7);
      break;
    case LIR_retd:
      fnRet = F64;
      returns = true;
      break;
    case LIR_reti: returns = true; break;
    case LIR_x:
    case LIR_xt:
    case LIR_xf:
    case LIR_xbarrier:
    case LIR_brsavpc:
    case LIR_restorepc:
    case LIR_pushstate:
    case LIR_popstate: fail("guard/side-exit LIR"); break;
    default: break;
    }
  }

  shareAllocations();
}

// Gives LIR_allocp with disjoint lifetimes the same place, as nanojit does (arReserve, arFree): one lives
// from its definition to its last use, LIR_livep included, which is how CodegenLIR keeps one across a
// loop. Without this a method with many calls has a frame of megabytes, every call with its own arguments,
// and recursion ends far sooner than in Flash.
// One whose address is used for anything but loads, stores, calls and LIR_livep keeps a place of its own.
void MethodCompiler::shareAllocations() {
  Numbers last(nins, -1), own(nins, 0);
  for (uint32_t k = 0; k < nins; k++) {
    LIns *i = ins[k];
    Operands operands(i);
    for (uint32_t a = 0; a < operands.count; a++) {
      LIns *x = operands.at[a];
      if (!x->isop(LIR_allocp)) {
        continue;
      }
      last[pos(x)] = (int32_t)k;
      bool address = i->isCall() || i->isop(LIR_livep) || i->isLoad() || (i->isStore() && a == 1);
      if (!address) {
        own[pos(x)] = 1;
      }
    }
  }

  // for each 8 bytes of the frame, the last instruction that needs what is there
  Numbers until(frameSize / 8 + 1, -1);
  uint32_t end = 0;
  for (uint32_t k = 0; k < nins; k++) {
    if (allocOff[k] < 0) {
      continue;
    }
    int32_t need = (ins[k]->size() + 7) / 8, at = 0, run = 0;
    while (run < need) {
      run = until[at + run] < (int32_t)k ? run + 1 : 0;
      if (run == 0) {
        do {
          at++;
        } while (until[at] >= (int32_t)k);
      }
    }
    for (int32_t j = at; j < at + need; j++) {
      until[j] = own[k] ? (int32_t)nins : last[k];
    }
    allocOff[k] = at * 8;
    if ((uint32_t)(at + need) * 8 > end) {
      end = (uint32_t)(at + need) * 8;
    }
  }
  frameSize = end;
}

// A block starts at the method's start, at each label, and after the setjmp.
void MethodCompiler::numberBlocks() {
  blockOf.fill(nins, -1);
  for (uint32_t k = 0; k < nins; k++) {
    bool resumes = setjmpPos >= 0 && (int)k == setjmpPos + 1;
    if (k == 0 || ins[k]->isop(LIR_label) || resumes) {
      blockOf[k] = nblocks++;
    }
    if (resumes) {
      resumeBlock = blockOf[k];
    }
  }
  reflashed_jit_wstats[2] += nblocks;
}

// An int/pointer value used in another block, or after a call that may collect, lives in a wasm local the
// collector cannot see; give it a frame slot written at its definition.
void MethodCompiler::spillForCollector() {
  Numbers block(nins, -1), callsBefore(nins + 1, 0);
  int b = -1, calls = 0;
  for (uint32_t k = 0; k < nins; k++) {
    if (blockOf[k] >= 0) {
      b = blockOf[k];
    }
    block[k] = b;
    callsBefore[k] = calls;
    // "pure" helpers allocate too (string concat, number boxing)
    if (ins[k]->isCall()) {
      calls++;
    }
  }
  callsBefore[nins] = calls;

  spillOff.fill(nins, -1);
  for (uint32_t k = 0; k < nins; k++) {
    Operands operands(ins[k]);
    for (uint32_t a = 0; a < operands.count; a++) {
      LIns *x = operands.at[a];
      if (!x->isI() || x->isop(LIR_allocp)) {
        continue;
      }
      int32_t d = pos(x);
      if (spillOff[d] < 0 && (block[d] != block[k] || callsBefore[k] > callsBefore[d + 1])) {
        spillOff[d] = 0;  // placed by assignLocals
      }
    }
  }
}
