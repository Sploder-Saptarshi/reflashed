/* The order AVM1's ActionAdd (SWF 4) and ActionMultiply convert their operands in: Flash Player for Windows
   calls the left one's valueOf() first, the lifted Mac code the right one's. native/avm1/tables/calls.tsv
   sends these calls of CorePlayer::HandleDoActions here. */
#include "../../air-names.h"

typedef unsigned Atom;  // ScriptAtom: one tagged word
void ActionScriptStack_Pop(Atom *ret, void *stack, _Bool *empty);
void ActionScriptStack_Push(void *stack, const Atom *a);

// Pop, convert, pop, convert. The entry under the top comes first, the sum is the same.
void reflashed_avm1_pop_second(Atom *ret, void *stack, _Bool *empty) {
  Atom top, second;
  ActionScriptStack_Pop(&top, stack, empty);
  ActionScriptStack_Pop(&second, stack, empty);
  ActionScriptStack_Push(stack, &top);
  *ret = second;
}
