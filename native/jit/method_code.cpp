// The instructions of a method, as wasm.
#include "method_compiler.h"

void MethodCompiler::emit(LIns *i, int cur) {
  LOpcode op = i->opcode();
  int32_t p = pos(i);
  if (!i->isV() && uses[p] == 0 && !hasEffect(i)) {
    return;  // dead value
  }
  switch (op) {
  case LIR_start:
  case LIR_regfence:
  case LIR_livei:
  case LIR_lived:
  case LIR_file:
  case LIR_line:
  case LIR_pc:
  case LIR_comment:
  case LIR_safe:
  case LIR_endsafe:
  case LIR_memfence:
  case LIR_label:
  case LIR_immi:
  case LIR_immd:
  case LIR_allocp: return;
  case LIR_parami:
    if (i->paramKind() == 0) {
      lget(i->paramArg());
      set(i);
    }
    // callee-saved register params: meaningless here
    else {
      i32c(0);
      set(i);
    }
    return;
  case LIR_unreachable: code.b(UNREACHABLE); return;
  case LIR_reti:
  case LIR_retd:
    get(i->oprnd1());
    lget(L_OLDSP);
    code.b(GLOBAL_SET);
    code.u(0);
    code.b(RETURN);
    return;
  // loads
  case LIR_ldi:
  case LIR_ldc2i:
  case LIR_lds2i:
  case LIR_lduc2ui:
  case LIR_ldus2ui:
  case LIR_ldd:
  case LIR_ldf2d: {
    if (variable[p] >= 0) {
      lget(variable[p]);
      set(i);
      return;
    }
    if (pollLoop >= 0 && isPollCount(i->oprnd1())) {
      lget(L_POLLS);
      set(i);
      return;
    }
    int32_t d = i->disp();
    addr(i->oprnd1(), d);
    switch (op) {
    case LIR_ldi:
      code.b(I32_LOAD);
      memarg(d, 0);
      break;
    case LIR_ldc2i:
      code.b(I32_LOAD8_S);
      memarg(d, 0);
      break;
    case LIR_lds2i:
      code.b(I32_LOAD16_S);
      memarg(d, 0);
      break;
    case LIR_lduc2ui:
      code.b(I32_LOAD8_U);
      memarg(d, 0);
      break;
    case LIR_ldus2ui:
      code.b(I32_LOAD16_U);
      memarg(d, 0);
      break;
    case LIR_ldd:
      code.b(F64_LOAD);
      memarg(d, 0);
      break;
    // ldf2d
    default:
      code.b(F32_LOAD);
      memarg(d, 0);
      code.b(F64_PROMOTE_F32);
      break;
    }
    set(i);
    return;
  }
  // stores: oprnd1 = value, oprnd2 = base
  case LIR_sti:
  case LIR_sti2c:
  case LIR_sti2s:
  case LIR_std:
  case LIR_std2f: {
    int32_t d = i->disp();
    addr(i->oprnd2(), d);
    get(i->oprnd1());
    if (variable[p] >= 0) {
      code.b(LOCAL_TEE);
      code.u(variable[p]);
    }
    if (pollLoop >= 0 && isPollCount(i->oprnd2())) {
      code.b(LOCAL_TEE);
      code.u(L_POLLS);
    }
    switch (op) {
    case LIR_sti: code.b(I32_STORE); break;
    case LIR_sti2c: code.b(I32_STORE8); break;
    case LIR_sti2s: code.b(I32_STORE16); break;
    case LIR_std: code.b(F64_STORE); break;
    // std2f
    default:
      code.b(F32_DEMOTE_F64);
      code.b(F32_STORE);
      break;
    }
    memarg(d, 0);
    return;
  }
  case LIR_callv:
  case LIR_calli:
  case LIR_calld: {
    const CallInfo *ci = i->callInfo();
    uint32_t argc = i->argc();
    if (isSetjmp(i)) {
      // setjmp(jmpbuf): clear the id the interpreter's setjmp test reads, remember the buffer,
      // return 0 now and val after a longjmp to it (see the catch in writeBody())
      get(i->arg(argc - 1));
      code.b(LOCAL_TEE);
      code.u(L_SJENV);
      i32c(0);
      code.b(I32_STORE);
      memarg(0, 0);
      i32c(0);
      lset(L_SJRES);
      return;  // the call's local is L_SJRES (see assignLocals)
    }
    if (writeInline(i)) {
      return;
    }
    bool ind = ci->isIndirect();
    for (int32_t a = (int32_t)argc - 1 - (ind ? 1 : 0); a >= 0; a--) {
      get(i->arg(a));
    }
    if (ind) {
      get(i->arg(argc - 1));
    } else {
      i32c((int32_t)ci->_address);
    }
    code.b(::CALL_INDIRECT);  // nanojit has one too
    code.u(signatureIndex(ci));
    code.u(0);  // the table
    if (!i->isV()) {
      if (uses[p]) {
        set(i);
      } else {
        code.b(DROP);
      }
    }
    if (pollLoop >= 0 && isPollHandler(i)) {
      loadPolls();
    }
    return;
  }
  case LIR_j: jumpTo(cur, targetBlock(i->getTarget()), 0); return;
  case LIR_jt:
  case LIR_jf: condJump(cur, targetBlock(i->getTarget()), i->oprnd1(), op == LIR_jt); return;
  case LIR_jtbl: {
    uint32_t n = i->getTableSize();
    // block $e[n-1] .. block $e[0] (br_table) end: jump to target 0, end: target 1, ...
    for (uint32_t k = 0; k < n; k++) {
      code.b(BLOCK);
      code.b(VOIDT);
    }
    get(i->oprnd1());
    code.b(BR_TABLE);
    code.u(n);
    for (uint32_t k = 0; k < n; k++) {
      code.u(k);
    }
    code.u(n - 1);
    for (uint32_t k = 0; k < n; k++) {
      code.b(END);
      // now inside n-1-k of the $e blocks
      jumpTo(cur, targetBlock(i->getTarget(k)), n - 1 - k);
    }
    return;
  }
  case LIR_addjovi:
  case LIR_subjovi:
  case LIR_muljovi: {
    get(i->oprnd1());
    code.b(I64_EXTEND_I32_S);
    get(i->oprnd2());
    code.b(I64_EXTEND_I32_S);
    code.b(op == LIR_addjovi ? I64_ADD : op == LIR_subjovi ? I64_SUB : I64_MUL);
    code.b(LOCAL_TEE);
    code.u(L_TMP64);
    code.b(I32_WRAP_I64);
    set(i);
    // overflowed: jump
    lget(L_TMP64);
    get(i);
    code.b(I64_EXTEND_I32_S);
    code.b(I64_NE);
    jumpIf(cur, targetBlock(i->getTarget()));
    return;
  }
  default: break;
  }
  // pure value computations
  switch (op) {
  case LIR_eqi:
  case LIR_lti:
  case LIR_gti:
  case LIR_lei:
  case LIR_gei:
  case LIR_ltui:
  case LIR_gtui:
  case LIR_leui:
  case LIR_geui: {
    static const uint8_t o[] = {I32_EQ,   I32_LT_S, I32_GT_S, I32_LE_S, I32_GE_S,
                                I32_LT_U, I32_GT_U, I32_LE_U, I32_GE_U};
    get(i->oprnd1());
    get(i->oprnd2());
    code.b(o[op - LIR_eqi]);
    break;
  }
  case LIR_eqd:
  case LIR_ltd:
  case LIR_gtd:
  case LIR_led:
  case LIR_ged: {
    static const uint8_t o[] = {F64_EQ, F64_LT, F64_GT, F64_LE, F64_GE};
    get(i->oprnd1());
    get(i->oprnd2());
    code.b(o[op - LIR_eqd]);
    break;
  }
  case LIR_negi:
    i32c(0);
    get(i->oprnd1());
    code.b(I32_SUB);
    break;
  case LIR_noti:
    get(i->oprnd1());
    i32c(-1);
    code.b(I32_XOR);
    break;
  case LIR_addi:
  case LIR_subi:
  case LIR_muli:
  case LIR_andi:
  case LIR_ori:
  case LIR_xori:
  case LIR_lshi:
  case LIR_rshi:
  case LIR_rshui: {
    uint8_t o = 0;
    switch (op) {
    case LIR_addi: o = I32_ADD; break;
    case LIR_subi: o = I32_SUB; break;
    case LIR_muli: o = I32_MUL; break;
    case LIR_andi: o = I32_AND; break;
    case LIR_ori: o = I32_OR; break;
    case LIR_xori: o = I32_XOR; break;
    case LIR_lshi: o = I32_SHL; break;
    case LIR_rshi: o = I32_SHR_S; break;
    default: o = I32_SHR_U; break;
    }
    get(i->oprnd1());
    get(i->oprnd2());
    code.b(o);
    break;
  }
  case LIR_negd:
    get(i->oprnd1());
    code.b(F64_NEG);
    break;
  case LIR_absd:
    get(i->oprnd1());
    code.b(F64_ABS);
    break;
  case LIR_sqrtd:
    get(i->oprnd1());
    code.b(F64_SQRT);
    break;
  case LIR_addd:
  case LIR_subd:
  case LIR_muld:
  case LIR_divd: {
    static const uint8_t o[] = {F64_ADD, F64_SUB, F64_MUL, F64_DIV};
    get(i->oprnd1());
    get(i->oprnd2());
    code.b(o[op - LIR_addd]);
    break;
  }
  case LIR_cmovi:
  case LIR_cmovd:
    get(i->oprnd2());
    get(i->oprnd3());
    get(i->oprnd1());
    code.b(SELECT);
    break;
  case LIR_i2d:
    get(i->oprnd1());
    code.b(F64_CONVERT_I32_S);
    break;
  case LIR_ui2d:
    get(i->oprnd1());
    code.b(F64_CONVERT_I32_U);
    break;
  case LIR_d2i:
    get(i->oprnd1());
    code.b(NUMERIC_PREFIX);
    code.u(I32_TRUNC_SAT_F64_S);
    break;
  case LIR_dlo2i:
    get(i->oprnd1());
    code.b(I64_REINTERPRET_F64);
    code.b(I32_WRAP_I64);
    break;
  case LIR_dhi2i:
    get(i->oprnd1());
    code.b(I64_REINTERPRET_F64);
    code.b(I64_CONST);
    code.s(32);
    code.b(I64_SHR_U);
    code.b(I32_WRAP_I64);
    break;
  case LIR_ii2d:
    get(i->oprnd1());
    code.b(I64_EXTEND_I32_U);
    get(i->oprnd2());
    code.b(I64_EXTEND_I32_U);
    code.b(I64_CONST);
    code.s(32);
    code.b(I64_SHL);
    code.b(I64_OR);
    code.b(F64_REINTERPRET_I64);
    break;
  default:
    fail("unsupported LIR opcode");
    if (reflashed_jit_trace & 3) {
      printf("jit: unsupported LIR opcode %d\n", (int)op);
    }
    return;
  }
  set(i);
}

// The blocks in LIR's order, behind the table that all jumps back go through
void MethodCompiler::writeWithTable() {
  for (int b = 0; b < nblocks; b++) {
    code.b(BLOCK);
    code.b(VOIDT);
  }
  lget(L_BB);
  code.b(BR_TABLE);
  code.u(nblocks);
  for (int b = 0; b < nblocks; b++) {
    code.u(b);
  }
  code.u(0);
  int cur = -1;
  for (uint32_t k = 0; k < nins && ok; k++) {
    if (blockOf[k] >= 0) {
      code.b(END);
      cur = blockOf[k];
    }
    emit(ins[k], cur);
  }
}

void MethodCompiler::writeBody() {
  // prologue
  code.b(GLOBAL_GET);
  code.u(0);
  code.b(LOCAL_TEE);
  code.u(L_OLDSP);
  // The stack check (#1023) measures the shadow stack, of which a movie may take 512 KB, while the
  // browser's own stack (984 KB in Chromium) holds the locals and runs out first: a frame takes at least
  // half of what the function, and the helper it calls the next one through, may take of that. No less than
  // that either, or recursion ends long before Flash Player's does.
  uint32_t native = (4 * nI32 + 8 * nF64 + 240) / 2;
  i32c((int32_t)(frameSize > native ? frameSize : native));
  code.b(I32_SUB);
  i32c(-16);
  code.b(I32_AND);
  code.b(LOCAL_TEE);
  code.u(L_FRAME);
  code.b(GLOBAL_SET);
  code.u(0);
  // loop $dispatch
  bool dispatches = !nordered || setjmpPos >= 0;
  if (dispatches) {
    code.b(LOOP);
    code.b(VOIDT);
  }
  // try
  if (setjmpPos >= 0) {
    code.b(TRY);
    code.b(VOIDT);
  }
  if (nordered) {
    writeOrdered();
  } else {
    writeWithTable();
  }
  if (setjmpPos >= 0) {
    // catch $longjmp (WasmLongjmpArgs*): ours if args->env == our jmpbuf
    code.b(CATCH);
    code.u(0);
    code.b(LOCAL_TEE);
    code.u(L_TMP);
    code.b(I32_LOAD);
    memarg(0, 2);
    lget(L_SJENV);
    code.b(I32_EQ);
    code.b(IF);
    code.b(VOIDT);
    lget(L_TMP);
    code.b(I32_LOAD);
    memarg(4, 2);
    lset(L_SJRES);
    lget(L_FRAME);
    code.b(GLOBAL_SET);
    code.u(0);
    i32c(resumeBlock);
    lset(L_BB);
    code.b(BR);
    code.u(2);
    code.b(END);
    // rethrow
    code.b(RETHROW);
    code.u(0);
    code.b(END);  // end try
  }
  if (dispatches) {
    code.b(END);  // end loop
  }
  code.b(UNREACHABLE);  // unreachable (every path returned)
  code.b(END);  // end function
  // V8's limit is 7,654,321 bytes per function body
  if (code.n > 7600000) {
    fail("function too large");
  }
}
