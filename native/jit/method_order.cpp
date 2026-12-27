// The order in which a method's blocks are written, so that its loops become loops of wasm.
//
// LIR has them as ActionScript's compiler leaves them: a loop's condition at the end, and a jump to it from
// before the loop, which wasm cannot express. With a loop's header (the block through which it is entered)
// first and the rest of the loop right after it, every jump either leaves blocks or goes back to the header
// of a loop around it. Nothing else depends on this order: which values may share a local or a place in the
// frame follows from LIR's.
#include "method_compiler.h"

namespace {

const int NONE = -1;

// The jumps from one block to others; those added last come first
struct Edges {
  Numbers first, next, block;
  uint32_t count, cap;

  explicit Edges(int blocks) : first(blocks, NONE), count(0), cap(0) {}

  void add(int from, int to) {
    if (count == cap) {
      cap = cap ? cap * 2 : 64;
      next.resize(cap);
      block.resize(cap);
    }
    next[count] = first[from];
    block[count] = to;
    first[from] = (int32_t)count++;
  }
};

bool endsBlock(LIns *i) {
  switch (i->opcode()) {
  case LIR_j:
  case LIR_jtbl:
  case LIR_reti:
  case LIR_retd:
  case LIR_unreachable: return true;
  default: return false;
  }
}

// Finds the loops of a method, as Havlak does ("Nesting of Reducible and Irreducible Loops", 1997)
class Loops {
  int nblocks;
  Edges &out;
  Edges in;
  Numbers enter, leave;  // block -> when the search came to it, and when it was done with it (NONE: never)
  Numbers preorder;
  Numbers partOf;  // block -> a loop found so far that it is in (its header), or itself

  bool isAbove(int a, int b) { return enter[a] <= enter[b] && leave[a] >= leave[b]; }

  int outermost(int b) {
    int root = b;
    while (partOf[root] != root) {
      root = partOf[root];
    }
    while (partOf[b] != root) {
      int above = partOf[b];
      partOf[b] = root;
      b = above;
    }
    return root;
  }

public:
  Numbers innermost;  // block -> the header of the loop it is in, not counting one it heads itself
  Numbers isHeader;
  Numbers reversePostorder;
  int reached;

  Loops(int blocks, Edges &jumps)
      : nblocks(blocks), out(jumps), in(blocks), enter(blocks, NONE), leave(blocks, NONE),
        preorder(blocks, 0), partOf(blocks, 0), innermost(blocks, NONE), isHeader(blocks, 0),
        reversePostorder(blocks, 0), reached(0) {
    search();
  }

  void search() {
    Numbers stack(nblocks, 0), edge(nblocks, NONE);
    int depth = 0, left = 0;
    for (int b = 0; b < nblocks; b++) {
      edge[b] = out.first[b];
      partOf[b] = b;
    }
    preorder[reached] = 0;
    enter[0] = reached++;
    stack[depth++] = 0;
    while (depth) {
      int b = stack[depth - 1];
      int32_t e = edge[b];
      if (e == NONE) {
        reversePostorder[left] = b;
        leave[b] = left++;
        depth--;
        continue;
      }
      edge[b] = out.next[e];
      int to = out.block[e];
      in.add(to, b);
      if (enter[to] == NONE) {
        preorder[reached] = to;
        enter[to] = reached++;
        stack[depth++] = to;
      }
    }
    for (int a = 0, b = left - 1; a < b; a++, b--) {
      int32_t t = reversePostorder[a];
      reversePostorder[a] = reversePostorder[b];
      reversePostorder[b] = t;
    }
  }

  // False: a loop can be entered in more than one place.
  bool find() {
    Numbers body(nblocks, 0), addedTo(nblocks, NONE);
    for (int n = reached - 1; n >= 0; n--) {
      int header = preorder[n], count = 0;
      for (int32_t e = in.first[header]; e != NONE; e = in.next[e]) {
        int from = in.block[e];
        if (!isAbove(header, from)) {
          continue;
        }
        isHeader[header] = 1;
        from = outermost(from);
        if (from != header && addedTo[from] != header) {
          addedTo[from] = header;
          body[count++] = from;
        }
      }
      for (int at = 0; at < count; at++) {
        int b = body[at];
        for (int32_t e = in.first[b]; e != NONE; e = in.next[e]) {
          if (isAbove(b, in.block[e])) {
            continue;  // a jump back, of a loop inside
          }
          int from = outermost(in.block[e]);
          if (!isAbove(header, from)) {
            return false;
          }
          if (from != header && addedTo[from] != header) {
            addedTo[from] = header;
            body[count++] = from;
          }
        }
      }
      for (int at = 0; at < count; at++) {
        innermost[body[at]] = header;
        partOf[body[at]] = header;
      }
    }
    return true;
  }
};

}  // namespace

// Adds the jumps of all blocks to `out`: to the next block last, of the others the first one last, so that a
// search that takes them in turn leaves blocks where they are unless they have to move.
static void findJumps(MethodCompiler &method, Edges &out) {
  for (int b = 0; b < method.nblocks; b++) {
    int32_t k = method.blockStart[b], end = method.blockStart[b + 1];
    while (k < end && !endsBlock(method.ins[k])) {
      k++;
    }
    method.fallsThrough[b] = k == end && b + 1 < method.nblocks;
    method.blockEnd[b] = k == end ? end : k + 1;
    if (method.fallsThrough[b]) {
      out.add(b, b + 1);
    }

    for (k = method.blockStart[b]; k < method.blockEnd[b]; k++) {
      LIns *i = method.ins[k];
      switch (i->opcode()) {
      case LIR_j:
      case LIR_jt:
      case LIR_jf:
      case LIR_addjovi:
      case LIR_subjovi:
      case LIR_muljovi: out.add(b, method.targetBlock(i->getTarget())); break;
      case LIR_jtbl:
        for (uint32_t t = 0; t < i->getTableSize(); t++) {
          out.add(b, method.targetBlock(i->getTarget(t)));
        }
        break;
      default: break;
      }
    }
  }
}

// Fills in `order` and what goes with it. If a loop can be entered in more than one place, `order` stays
// empty: the blocks are then written in LIR's order, and the jumps back go through a table (see writeBody).
void MethodCompiler::orderBlocks() {
  blockStart.fill(nblocks + 1, (int32_t)nins);
  blockEnd.fill(nblocks, 0);
  fallsThrough.fill(nblocks, 0);
  for (uint32_t k = 0; k < nins; k++) {
    if (blockOf[k] >= 0) {
      blockStart[blockOf[k]] = (int32_t)k;
    }
  }

  Edges out(nblocks);
  findJumps(*this, out);
  if (setjmpPos >= 0) {
    out.add(0, resumeBlock);  // where a longjmp goes on, by way of the method's start
  }
  if (!ok) {
    return;
  }
  Loops loops(nblocks, out);
  if (!loops.find() || (setjmpPos >= 0 && loops.innermost[resumeBlock] != NONE)) {
    return;
  }

  // what is in each loop, but not in one inside it, and at nblocks what is in none
  Numbers first(nblocks + 1, NONE), last(nblocks + 1, NONE), next(nblocks, NONE);
  for (int n = 0; n < loops.reached; n++) {
    int b = loops.reversePostorder[n], in = loops.innermost[b] == NONE ? nblocks : loops.innermost[b];
    if (first[in] == NONE) {
      first[in] = b;
    } else {
      next[last[in]] = b;
    }
    last[in] = b;
  }

  order.fill(nblocks, NONE);
  place.fill(nblocks, NONE);
  loopEnd.fill(nblocks, NONE);
  Numbers around(nblocks + 1, 0), at(nblocks + 1, NONE);
  int count = 0, depth = 0;
  around[depth] = nblocks;
  at[depth++] = first[nblocks];
  while (depth) {
    int b = at[depth - 1];
    if (b == NONE) {
      depth--;
      if (around[depth] < nblocks) {
        loopEnd[around[depth]] = count;
      }
      continue;
    }
    at[depth - 1] = next[b];
    place[b] = count;
    order[count++] = b;
    if (loops.isHeader[b]) {
      around[depth] = b;
      at[depth++] = first[b];
    }
  }
  nordered = count;

  // which blocks are jumped forward to
  Numbers isTarget(nblocks, 0);
  for (int n = 0; n < nordered; n++) {
    int b = order[n];
    for (int32_t e = out.first[b]; e != NONE; e = out.next[e]) {
      int to = out.block[e];
      bool isNext = fallsThrough[b] && out.next[e] == NONE && place[to] == n + 1;
      if (place[to] > n && !isNext) {
        isTarget[to] = 1;
      }
    }
  }
  targets.fill(nblocks + 1, NONE);
  nextTarget.fill(nblocks, NONE);
  for (int n = 0; n < nordered; n++) {
    int b = order[n], in = loops.innermost[b] == NONE ? nblocks : loops.innermost[b];
    if (isTarget[b]) {
      nextTarget[b] = targets[in];
      targets[in] = b;
    }
  }
  targetLevel.fill(nblocks, NONE);
  loopLevel.fill(nblocks, NONE);
}

// Opens a wasm block around everything up to each of the blocks that are jumped forward to from inside loop
// `header`.
void MethodCompiler::openTargets(int header) {
  for (int b = targets[header]; b != NONE; b = nextTarget[b]) {
    code.b(BLOCK);
    code.b(VOIDT);
    targetLevel[b] = level++;
  }
}

// Every turn of a loop counts reflashed_poll_left down and calls the handler at 0. In a loop that calls
// nothing else that could change it, the count is kept in a local as well, so that a turn does not wait for
// the store of the one before.
bool MethodCompiler::countsPolls(int header) {
  for (int n = place[header]; n < loopEnd[header]; n++) {
    int b = order[n];
    for (int32_t k = blockStart[b]; k < blockEnd[b]; k++) {
      if (ins[k]->isCall() && !ins[k]->callInfo()->_isPure && !isPollHandler(ins[k])) {
        return false;
      }
    }
  }
  return true;
}

void MethodCompiler::loadPolls() {
  i32c((int32_t)(uintptr_t)&reflashed_poll_left);
  code.b(I32_LOAD);
  memarg(0, 2);
  lset(L_POLLS);
}

void MethodCompiler::writeOrdered() {
  level = 0;
  pollLoop = NONE;
  openTargets(nblocks);
  if (setjmpPos >= 0) {
    lget(L_BB);
    code.b(BR_IF);
    code.u(level - 1 - targetLevel[resumeBlock]);
  }
  Numbers open(nblocks + 1, 0);
  int depth = 0;
  for (int n = 0; n < nordered && ok; n++) {
    int b = order[n];
    if (targetLevel[b] != NONE) {
      code.b(END);
      level--;
    }
    if (loopEnd[b] != NONE) {
      if (pollLoop == NONE && countsPolls(b)) {
        pollLoop = b;
        loadPolls();
      }
      code.b(LOOP);
      code.b(VOIDT);
      loopLevel[b] = level++;
      open[depth++] = b;
      openTargets(b);
    }

    for (int32_t k = blockStart[b]; k < blockEnd[b]; k++) {
      emit(ins[k], b);
    }
    if (!fallsThrough[b]) {
      code.b(UNREACHABLE);
    } else if (place[b + 1] != n + 1) {
      jumpTo(b, b + 1, 0);
    }
    while (depth && loopEnd[open[depth - 1]] == n + 1) {
      code.b(END);
      level--;
      depth--;
      if (open[depth] == pollLoop) {
        pollLoop = NONE;
      }
    }
  }
}
