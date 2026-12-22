/* The order AVM1's + and * convert their operands in: Flash Player for Windows calls the left one's valueOf() first, the
   lifted Mac code the right one's. tools/air/fp35/calls.tsv sends these calls of CorePlayer::HandleDoActions here. */
typedef unsigned Atom;   // ScriptAtom: one tagged word
void _ZN17ActionScriptStack3PopEPb(Atom *ret, void *stack, _Bool *empty);
void _ZN17ActionScriptStack4PushERK10ScriptAtom(void *stack, const Atom *a);
_Bool _ZN10CorePlayer11ToPrimitiveERK10ScriptAtomRS0_i(void *cp, const Atom *a, Atom *out, int hint);

// ActionAdd (SWF 4), ActionMultiply: pop, convert, pop, convert. The entry under the top comes first, the sum is the same.
void air_avm1_pop_second(Atom *ret, void *stack, _Bool *empty) {
  Atom top, second;
  _ZN17ActionScriptStack3PopEPb(&top, stack, empty);
  _ZN17ActionScriptStack3PopEPb(&second, stack, empty);
  _ZN17ActionScriptStack4PushERK10ScriptAtom(stack, &top);
  *ret = second;
}
// ActionAdd2: the right operand is `a`, the left one lies in the frame slot below it (8 bytes, the arm64 frame's)
_Bool air_avm1_both_primitive(void *cp, Atom *a, Atom *out, int hint) {
  Atom *left = a - 2;
  if (_ZN10CorePlayer11ToPrimitiveERK10ScriptAtomRS0_i(cp, left, out, hint)) *left = *out;
  return _ZN10CorePlayer11ToPrimitiveERK10ScriptAtomRS0_i(cp, a, out, hint);
}
_Bool air_avm1_is_primitive(void *cp, const Atom *a, Atom *out, int hint) { (void)cp; (void)a; (void)out; (void)hint; return 0; }
