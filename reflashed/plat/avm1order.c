/* The order AVM1's ActionAdd (SWF 4) and ActionMultiply convert their operands in: Flash Player for Windows
   calls the left one's valueOf() first, the lifted Mac code the right one's. tools/air/fp35/calls.tsv sends
   these calls of CorePlayer::HandleDoActions here. */
typedef unsigned Atom;  // ScriptAtom: one tagged word
void _ZN17ActionScriptStack3PopEPb(Atom *ret, void *stack, _Bool *empty);
void _ZN17ActionScriptStack4PushERK10ScriptAtom(void *stack, const Atom *a);

// Pop, convert, pop, convert. The entry under the top comes first, the sum is the same.
void air_avm1_pop_second(Atom *ret, void *stack, _Bool *empty) {
  Atom top, second;
  _ZN17ActionScriptStack3PopEPb(&top, stack, empty);
  _ZN17ActionScriptStack3PopEPb(&second, stack, empty);
  _ZN17ActionScriptStack4PushERK10ScriptAtom(stack, &top);
  *ret = second;
}
