"""Attach Vita span helpers and an optional trace to the pinned translation."""
from pathlib import Path
import re
import sys


PATCHES = (
    (
        "005a2020",
        "005a2048",
        "    if (!c->eflags_zf) { RECOMP_BACKEDGE(c); goto L_005a2048; }",
        "vita_expand_palette_span",
    ),
    (
        "005a2790",
        "005a2910",
        "    {   /* 005a2927 CMP EAX,EBX */",
        "vita_copy_sprite_span",
    ),
)
MATCH_ROUTINES = (
    ("00529160", 63, 0),
    ("00529f30", 58, 63),
    ("00534910", 12, 121),
    ("0052f800", 8, 133),
    ("005307a0", 3, 141),
    ("00531d00", 29, 144),
    ("00531960", 12, 173),
    ("0055dc00", 42, 185),
    ("0055fda0", 112, 227),
    ("00561480", 34, 339),
    ("0053f630", 3, 373),
    ("00542350", 37, 376),
    ("00526500", 110, 413),
    ("00546360", 3, 523),
    ("0055b280", 6, 526),
)
DRAW_LEDGER_SITES = {
    "0052999f", "00529b57", "00529a81", "00529646",
    "00529fe6", "00534a8e", "00534b2c", "0052f8ca", "0052f991",
    "005307ad", "00531f2f", "00531f79", "0053213d", "00531bfa", "00531cb0",
    "0055e123", "0055e503", "0055e44e", "0055e454",
}
MATCH_CALL = re.compile(r"^    \{   /\* ([0-9a-f]{8}) CALL [^\n]*\*/\n", re.MULTILINE)


def specialize(source, address, label, continuation, helper):
    signature = f"void fn_{address}(X86 *RECOMP_CTX c) {{"
    start = source.index(signature)
    end = source.index("\n}", start) + 2
    routine = source[start:end]
    entry = f"L_{label}: ;\n"
    if routine.count(entry) != 1 or routine.count(continuation) != 1:
        raise ValueError(f"unexpected translated raster loop at {address}")
    marker = f"vita_raster_{label}_done"
    routine = routine.replace(entry, entry + f"    if ({helper}(c)) goto {marker};\n")
    routine = routine.replace(continuation, f"{marker}: ;\n" + continuation)
    return source[:start] + routine + source[end:]


def specialize_opaque_copy(source):
    call = (
        "    {   /* 005a2949 CALL 0x005dc530 */\n"
        "        c->r[4] -= 4; wr32(c->r[4], 0x5a294eu);\n"
        "        CALL_FN(005dc530);\n"
        "    }"
    )
    if source.count(call) != 1:
        raise ValueError("unexpected translated opaque row call at 005a2949")
    copy = (
        "        if (!vita_opaque_rows || recomp_slow_calls ||\n"
        "                __atomic_load_n(&recomp_hooked[FIDX(005dc530)], __ATOMIC_ACQUIRE) ||\n"
        "                !vita_copy_opaque_sprite_row(c))\n"
        "            CALL_FN(005dc530);"
    )
    row = "L_005a2946: ;\n"
    branch = "    if (!c->eflags_zf) { RECOMP_BACKEDGE(c); goto L_005a2946; }"
    if source.count(row) != 1 or source.count(branch) != 1:
        raise ValueError("unexpected translated opaque row loop at 005a2946")
    batch = (
        "    if (vita_opaque_batch && vita_opaque_rows && !recomp_slow_calls &&\n"
        "            !__atomic_load_n(&recomp_hooked[FIDX(005dc530)], __ATOMIC_ACQUIRE) &&\n"
        "            vita_copy_opaque_sprite_batch(c))\n"
        "        goto vita_opaque_batch_done;\n"
    )
    source = source.replace(row, row + batch).replace(branch, "vita_opaque_batch_done: ;\n" + branch)
    return source.replace(call, call.replace("        CALL_FN(005dc530);", copy))


def specialize_projection_sort(source):
    loops = (
        ("005d77d0", "005d77e0", "vita_sort_swap_word"),
        ("005d7800", "005d7860", "vita_sort_short_swap_word"),
        ("005d7890", "005d7a40", "vita_sort_pivot_swap_word"),
    )
    dispatch = (
        "        if (t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE "
        "&& !recomp_frame_watch) recomp_shim_call(c, t_); else recomp_call(c, t_);"
    )
    direct = (
        "        if (vita_projection_sort_fast && t_ == 0x00542330u && !recomp_slow_calls &&\n"
        "                !recomp_frame_watch && !recomp_profile_enabled &&\n"
        "                !__atomic_load_n(&recomp_hooked[FIDX(00542330)], __ATOMIC_ACQUIRE))\n"
        "            FN(00542330)(c);\n"
        "        else " + dispatch.lstrip()
    )
    for (address, loop, helper), dispatch_count in zip(loops, (0, 1, 8)):
        branch = f"    if (!c->eflags_zf) {{ RECOMP_BACKEDGE(c); goto L_{loop}; }}"
        source = specialize(source, address, loop, branch, helper)
        start = source.index(f"void fn_{address}(X86 *RECOMP_CTX c) {{")
        end = source.index("\n}", start) + 2
        body = source[start:end]
        if body.count(dispatch) != dispatch_count:
            raise ValueError(f"unexpected comparator calls in {address}")
        source = source[:start] + body.replace(dispatch, direct) + source[end:]
    return source


def trace_match_calls(source, address, expected, first_slot):
    signature = f"static void body_{address}(X86 *RECOMP_CTX c, uint32_t entry_) {{"
    start = source.find(signature)
    if start < 0:
        start = source.index(f"void fn_{address}(X86 *RECOMP_CTX c) {{")
    end = source.index("\n}", start) + 2
    body = source[start:end]
    calls = list(MATCH_CALL.finditer(body))
    if len(calls) != expected:
        raise ValueError(f"unexpected number of calls in {address}: {len(calls)}")
    for slot, call in reversed(list(enumerate(calls, first_slot))):
        close = body.index("\n    }", call.end())
        ledger = call[1] in DRAW_LEDGER_SITES
        simulation = address in {"00526500", "0055b280"}
        draw = address == "00529160"
        tail = address in {"00534910", "00531d00", "0055dc00", "00546360"}
        enabled = "vita_simulation_call_trace" if simulation else {
            "00542350": "vita_projection_call_trace",
        }.get(address, "vita_match_call_trace")
        begin = "vita_simulation_call_begin" if simulation else "vita_match_call_begin"
        if draw:
            # Sparse mode keeps the call site that encloses the match update.
            if call[1] == "00529b57":
                enabled = "(vita_draw_site_trace || vita_match_call_trace)"
            else:
                enabled = "(vita_draw_site_trace == 1 || vita_match_call_trace)"
            begin = "vita_draw_site_begin"
        clock = f"{enabled} ? {begin}() : 0"
        ledger_flag = ""
        if tail:
            ledger_flag = "        const int vita_tail_call = vita_tick_tail_sites;\n"
            clock = f"vita_tail_call ? vita_tick_tail_begin() : ({clock})"
        if ledger:
            ledger_flag += "        const int vita_ledger_call = vita_draw_ledger;\n"
            clock = f"vita_ledger_call ? vita_draw_ledger_begin() : ({clock})"
        start_clock = ledger_flag + f"        const uint64_t vita_call_start = {clock};\n"
        end_clock = (
            f"\n        if (vita_call_start) vita_match_call_end({slot}, "
            f"0x{call[1]}u, vita_call_start);"
        )
        indirect = "CALL E" in call[0] or "CALL dword ptr" in call[0]
        if call[1] == "00531f79" or (indirect and (tail or ledger or simulation or address in {
                "00531960", "0055dc00", "0055fda0", "00542350", "00529160"})):
            if not body[call.end():close].startswith("        uint32_t t_ = "):
                raise ValueError(f"unexpected translated target at {call[1]}")
            target = "t_"
        elif simulation or draw or ledger or tail:
            target = re.search(r"CALL (0x[0-9a-f]+)", call[0])[1] + "u"
        else:
            target = None
        if target:
            finish = "vita_match_indirect_call_end"
            if tail:
                finish = "(vita_tail_call ? vita_draw_ledger_end : vita_match_indirect_call_end)"
            if ledger:
                finish = ("(vita_ledger_call || vita_tail_call ? vita_draw_ledger_end : vita_match_indirect_call_end)"
                          if tail else "(vita_ledger_call ? vita_draw_ledger_end : vita_match_indirect_call_end)")
            end_clock = (
                f"\n        if (vita_call_start) {finish}({slot}, "
                f"0x{call[1]}u, vita_call_start, {target});"
            )
        body = body[:call.end()] + start_clock + body[call.end():close] + end_clock + body[close:]
    return source[:start] + body + source[end:]


def trace_object_calls(source):
    signature = "void fn_0054fe20(X86 *RECOMP_CTX c) {"
    start = source.index(signature)
    end = source.index("\n}", start)
    body = source[start:end]
    sites = (
        ("0054fe4e", "EDX", "54fe50"),
        ("0054ff66", "0x005b3501", "54ff6b"),
        ("00550040", "EAX", "550042"),
        ("005500c2", "EDX", "5500c4"),
    )
    dispatch = ("        if (t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE "
                "&& !recomp_frame_watch) recomp_shim_call(c, t_); else recomp_call(c, t_);")
    for slot, (pc, operand, return_pc) in enumerate(sites):
        if operand.startswith("0x"):
            declaration = ""
            call = "        CALL_FN(005b3501);"
            target = operand + "u"
        else:
            register = {"EAX": 0, "EDX": 2}[operand]
            declaration = f"        uint32_t t_ = c->r[{register}];\n"
            call = dispatch
            target = "t_"
        header = f"    {{   /* {pc} CALL {operand} */\n"
        push = f"        c->r[4] -= 4; wr32(c->r[4], 0x{return_pc}u);\n"
        original = header + declaration + push + call + "\n    }"
        if body.count(original) != 1:
            raise ValueError(f"unexpected translated object call at {pc}")
        begin = ("        uint32_t generation_;\n"
                 "        const uint64_t started_ = __atomic_load_n(&vita_focus_object_calls, __ATOMIC_RELAXED) "
                 f"? vita_object_call_begin({slot}, &generation_) : 0;\n")
        finish = (f"        if (started_) vita_object_call_end({slot}, generation_, started_, {target}, "
                  f"c->eip == 0x{return_pc}u);\n")
        if pc == "00550040":
            call = ("        const uint32_t point_object_ = c->r[R_ECX];\n"
                    "        if (vita_object_mask_points && !recomp_frame_watch &&\n"
                    f"                vita_read_ai_mask_point(c, t_, 0x{return_pc}u)) {{\n"
                    "            ++vita_object_mask_hits;\n"
                    "            if (vita_object_repeat_span && !c->r[R_EAX]) {\n"
                    "                const unsigned skipped_ = vita_skip_clear_object_points(c, point_object_);\n"
                    "                vita_object_repeat_steps += skipped_;\n"
                    "                vita_object_repeat_groups += skipped_ != 0;\n"
                    "            }\n"
                    "        } else {\n"
                    "    " + call + "\n"
                    "        }")
        body = body.replace(original, header + declaration + push + begin + call + "\n" + finish + "    }")
    return source[:start] + body + source[end:]


TICK_ROUTES = (
    "00534b7d", "00534bb2", "0052f8ca", "0052f991", "005307ad",
    "00531f2f", "00531f79", "00530697", "005306db", "00530707",
    "005319a2", "005319d2", "005319f2", "00531a28", "00531a8b",
    "00531b3f", "00531b73", "00531b81", "00531bfa",
)


def trace_tick_routes(source):
    for slot, pc in enumerate(TICK_ROUTES):
        pattern = re.compile(
            r"^(    \{   /\* " + pc + r" CALL (0x[0-9a-f]+|EAX|EDX) \*/\n)"
            r"(.*?)(^    \})", re.MULTILINE | re.DOTALL
        )

        def attach(match):
            target = match[2] + "u" if match[2].startswith("0x") else "t_"
            if target == "t_" and "        uint32_t t_ = " not in match[3]:
                raise ValueError(f"unexpected tick-route target at {pc}")
            return (
                match[1] + "        const uint64_t vita_tick_start = vita_tick_routes_enabled ? vita_tick_route_begin() : 0;\n"
                + match[3] + f"        if (vita_tick_start) vita_tick_route_end({slot}, vita_tick_start, {target});\n"
                + match[4]
            )

        source, count = pattern.subn(attach, source)
        if count != 1:
            raise ValueError(f"unexpected tick-route call at {pc}")
    return (
        "extern int vita_tick_routes_enabled;\n"
        "extern uint64_t vita_tick_route_begin(void);\n"
        "extern void vita_tick_route_end(unsigned, uint64_t, uint32_t);\n" + source
    )


def trace_message_transfers(source):
    transfers = (
        ("c->eip = 0x572d58u; recomp_jump(c, t_); return;",
         "c->eip = 0x572d58u; vita_trace_message_tail(c, t_); return;"),
        ("c->r[4] -= 4; wr32(c->r[4], 0x572de4u);\n"
         "        if (t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && !recomp_frame_watch)"
         " recomp_shim_call(c, t_); else recomp_call(c, t_);",
         "c->r[4] -= 4; wr32(c->r[4], 0x572de4u);\n"
         "        vita_trace_message_call(c, t_);"),
    )
    for old, new in transfers:
        if source.count(old) != 1:
            raise ValueError("unexpected transfer in 00572c80")
        source = source.replace(old, new)
    return source


def specialize_ai_division(source):
    for cdq, division in (("0054beb0", "0054beb1"), ("0054bec0", "0054bec1")):
        pair = (
            f"    c->r[2] = (uint32_t)((int32_t)c->r[0] >> 31);  /* {cdq} CDQ */\n"
            f"    idiv32(c, (uint32_t)(c->r[7]), 0x{division.lstrip('0')}u);  /* {division} IDIV EDI */"
        )
        if source.count(pair) != 1:
            raise ValueError(f"unexpected dividend construction at {division}")
        source = source.replace(pair, pair.replace("idiv32(", "vita_divide_cdq("))
    return source


def trace_ai_indirect(source):
    groups = (
        ("00548b9c",),
        ("0054d208",),
        ("0054bee4", "0054bef7", "0054bf11", "0054bf27", "0054bf3a", "0054bf49",
         "0054bf5b", "0054bf6a", "0054bf7d"),
        ("00549a3b",), ("00549ab3",), ("00549ae8",),
        ("0054a003",),
        ("0054ce77",),
        ("0054cf48", "0054cf5f", "0054cf79", "0054cf90", "0054cfa0", "0054cfb3",
         "0054cfc9", "0054cfdc", "0054cff2"),
    )
    generic_dispatch = (
        "        if (t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && "
        "!recomp_frame_watch) recomp_shim_call(c, t_); else recomp_call(c, t_);"
    )
    for slot, addresses in enumerate(groups):
        guard = "vita_ai_drop_trace" if slot >= 7 else "vita_ai_indirect_trace"
        for address in addresses:
            pattern = re.compile(
                r"(    \{   /\* " + address + r" CALL E[AD]X \*/\n"
                r"        uint32_t t_ = c->r\[[02]\];\n"
                r"        c->r\[4\] -= 4; wr32\(c->r\[4\], 0x[0-9a-f]+u\);\n)"
                + re.escape(generic_dispatch)
            )
            source, count = pattern.subn(
                lambda match: match[1]
                + f"        if ({guard}) vita_trace_ai_dispatch(c, t_, {slot});\n"
                + ("        else vita_ai_collision_site(c, t_);" if slot == 2
                   else generic_dispatch.replace("        if", "        else if", 1)),
                source,
            )
            if count != 1:
                raise ValueError(f"unexpected translated AI dispatch at {address}")
    return source


def specialize_ai_short_score(body, entry):
    body = body.replace(entry, entry + "    VitaAiScoreShape score_shape = {0};\n", 1)
    sites = (
        (0x549eb7, 0x549ec2, "0"),
        (0x549ee1, 0x549eec, "0"),
        (0x549f41, 0x549f4f, "R_EBP"),
        (0x549f91, 0x549f9f, "R_EDI"),
    )
    for point, footprint, y_register in sites:
        point_guard = f"        if (!vita_ai_score_points || !vita_try_ai_score_point(c, t_, 0x{point:x}u)) {{"
        continuation = f"    {{   /* {footprint:08x} TEST EAX,EAX */"
        if body.count(point_guard) != 1 or body.count(continuation) != 1:
            raise ValueError(f"unexpected short-score control flow at {point:08x}")
        # Successful fusion executes both original calls and supplies the
        # complete state seen at the TEST after the footprint call.
        label = f"vita_score_after_{footprint:08x}"
        body = body.replace(point_guard,
            "        if (vita_ai_short_score && vita_ai_score_points && vita_ai_mask_footprints &&\n"
            f"            vita_try_ai_short_score(&score_shape, c, t_, 0x{point:x}u, 0x{footprint:x}u, {y_register}))\n"
            f"            goto {label};\n"
            "        score_shape.valid = 0;\n" + point_guard)
        body = body.replace(continuation, f"{label}: ;\n" + continuation)
    if body.count("RECOMP_BACKEDGE(c);") != 5:
        raise ValueError("unexpected number of short-score backedges")
    return body.replace("RECOMP_BACKEDGE(c);",
        "if (c->backedge_count >= 4095u) score_shape.valid = 0; RECOMP_BACKEDGE(c);")


def specialize_ai_mask_points(source):
    pattern = re.compile(
        r"(    \{   /\* 00549[def][0-9a-f]{2} CALL E[AD]X \*/\n"
        r"        uint32_t t_ = c->r\[[02]\];\n"
        r"        c->r\[4\] -= 4; wr32\(c->r\[4\], (0x[0-9a-f]+u)\);\n)"
        r"(        if \(t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && "
        r"!recomp_frame_watch\) recomp_shim_call\(c, t_\); else recomp_call\(c, t_\);)")
    for address, expected, guard in (("00549d30", 15, "vita_ai_mask_points"),
                                      ("00549e90", 4, "vita_ai_score_points")):
        entry = f"void fn_{address}(X86 *RECOMP_CTX c) {{\n"
        start = source.index(entry)
        end = source.index("\n}", start)

        def specialize_call(match):
            helper = "vita_try_ai_score_point" if address == "00549e90" else "vita_try_ai_mask_point"
            return (match[1] + f"        if (!{guard} || !{helper}(c, t_, {match[2]})) {{\n"
                    + "    " + match[3] + "\n        }")

        body, count = pattern.subn(specialize_call, source[start:end])
        if count != expected:
            raise ValueError(f"unexpected number of mask point calls in {address}: {count}")
        if address == "00549d30":
            body = body.replace(entry, entry +
                "    if (vita_ai_mask_footprints && vita_try_ai_mask_footprint(c)) return;\n", 1)
        else:
            body = specialize_ai_short_score(body, entry)
        source = source[:start] + body + source[end:]
    return source



def specialize_ai_drop_mask(source):
    begin = "    c->r[1] = rd32(c->r[5]);  /* 0054cf38 MOV ECX,dword ptr [EBP] */"
    no_hit = "    c->r[0] = rd32((c->r[4] + 0x14u));  /* 0054cff8 MOV EAX,dword ptr [ESP + 0x14] */"
    if source.count(begin) != 1 or source.count(no_hit) != 1:
        raise ValueError("unexpected candidate collision checks at 0054cf38")
    fast = """    if (vita_ai_drop_mask && !vita_ai_drop_trace) {
        ++vita_ai_drop_mask_groups;
        const int result = vita_try_ai_drop_mask(c);
        if (result) {
            ++vita_ai_drop_mask_hits;
            if (result == 2) goto L_0054d00f;
            goto vita_ai_drop_clear;
        }
    }
"""
    return source.replace(begin, fast + begin).replace(no_hit, "vita_ai_drop_clear: ;\n" + no_hit)


def specialize_ai_drop_path_mask(source):
    begin = "void fn_0054dc40(X86 *RECOMP_CTX c) {"
    group = "L_0054dd80: ;"
    clear = "    c->r[1] = rd32((c->r[4] + 0x14u));  /* 0054de6b MOV ECX,dword ptr [ESP + 0x14] */"
    if any(source.count(marker) != 1 for marker in (begin, group, clear)):
        raise ValueError("unexpected translated drop path collision checks")
    source = source.replace(begin, begin + """
    const int use_path_mask = vita_ai_drop_path_mask && !vita_ai_drop_trace &&
        !vita_ai_indirect_trace && vita_ai_mask_range(c->r[R_ESP], 4) &&
        rd32(c->r[R_ESP]) == 0x0054e26du;""")
    source = source.replace(group, group + """
    if (use_path_mask) {
        const int result = vita_try_ai_drop_path_mask(c);
        if (result == 2)
            goto L_0054dec3;
        if (result == 1)
            goto vita_ai_drop_path_clear;
    }""")
    return source.replace(clear, "vita_ai_drop_path_clear: ;\n" + clear)


def specialize_ai_collision_neighborhood(source):
    beginning = "    c->r[5] = (c->r[7] + 0xfffffffcu);  /* 0054bed9 LEA EBP,[EDI + -0x4] */"
    clear = "    c->r[0] = rd32((c->r[4] + 0x18u));  /* 0054bf83 MOV EAX,dword ptr [ESP + 0x18] */"
    if source.count(beginning) != 1 or source.count(clear) != 1:
        raise ValueError("unexpected translated 0054be20 collision neighborhood")
    branch = """    if (vita_ai_collision_neighborhood_probe) ++vita_ai_collision_neighborhood_iterations;
    if (vita_ai_collision_neighborhood && !vita_ai_indirect_trace) {
        const int result = vita_try_ai_collision_neighborhood(c);
        if (result) {
            ++vita_ai_collision_neighborhood_hits;
            if (result == 2) goto L_0054bfb4;
            goto vita_ai_collision_clear;
        }
    }
"""
    return source.replace(beginning, branch + beginning).replace(clear, "vita_ai_collision_clear: ;\n" + clear)



def trace_entity_projection(source):
    signature = "static void body_0056b08a(X86 *RECOMP_CTX c, uint32_t entry_) {\n"
    start = source.index(signature)
    end = source.index("\n}", start)
    body = source[start:end]
    body = body.replace(signature, signature +
        "    const uint64_t vita_entity_sample = vita_entity_projection_enabled && !entry_\n"
        "        ? vita_entity_projection_begin(c->r[4] + 0x28u, 0x005424cdu) : 0;\n"
        "    unsigned vita_entity_last = 7;\n", 1)
    call = "    {   /* 0056b617 CALL 0x0056a700 */"
    if body.count(call) != 1:
        raise ValueError("expected final 0056b08a draw call")
    body = body.replace(call, "    vita_entity_last = 8;\n" + call)
    exits = ("0056b4cf", "0056b4f9", "0056b523", "0056b54e", "0056b56b", "0056b60a", "0056b623")
    for slot, address in enumerate(exits):
        ret = f"    c->eip = rd32(c->r[4]); c->r[4] += 20u; recomp_return(c); return;  /* {address} RET 0x10 */"
        if body.count(ret) != 1:
            raise ValueError(f"expected one projection return at {address}")
        route = "vita_entity_last" if address == "0056b623" else str(slot)
        event = f"    if (vita_entity_sample) vita_entity_projection_end({route}, vita_entity_sample);\n"
        body = body.replace(ret, event + ret)
    return source[:start] + body + source[end:]


def trace_projection_raster(source):
    start = source.index("void fn_005a2790(X86 *RECOMP_CTX c) {\n")
    end = source.index("\n}", start)
    body = source[start:end]
    for marker, probe in (
        ("    wr32((c->r[4] + 0x10u), (uint32_t)(c->r[0]));  /* 005a28fe MOV dword ptr [ESP + 0x10],EAX */\n",
         "vita_projection_raster_begin"),
        ("    wr32((c->r[4] + 0x10u), (uint32_t)(c->r[1]));  /* 005a2942 MOV dword ptr [ESP + 0x10],ECX */\n",
         "vita_projection_raster_begin"),
        ("L_005a2960: ;\n", "vita_projection_raster_end"),
    ):
        if body.count(marker) != 1:
            raise ValueError("unrecognized 005a2790 raster boundary")
        call = f"#ifdef VITA_PROJECTION_RASTER_PROBE\n    {probe}(c->r[5]);\n#endif\n"
        body = body.replace(marker, marker + call)
    return source[:start] + body + source[end:]


def trace_entity_blit(source):
    signature = "void fn_0056afb0(X86 *RECOMP_CTX c) {\n"
    start = source.index(signature)
    end = source.index("\n}", start)
    body = source[start:end]
    ret = "    c->eip = rd32(c->r[4]); c->r[4] += 32u; recomp_return(c); return;  /* 0056aff4 RET 0x1c */"
    if body.count(ret) != 1:
        raise ValueError("expected projection blit return")
    body = body.replace(signature, signature +
        "    const uint64_t vita_blit_sample = vita_entity_projection_enabled\n"
        "        ? vita_entity_projection_begin(c->r[4], 0x0056b564u) : 0;\n", 1)
    for callee, stage in (("0056a370", "VITA_ENTITY_PREPARE"), ("004f6910", "VITA_ENTITY_RASTER")):
        call = f"        CALL_FN({callee});"
        if body.count(call) != 1:
            raise ValueError(f"expected projection blit call to {callee}")
        body = body.replace(call,
            "        const uint64_t vita_blit_child = vita_blit_sample\n"
            "            ? vita_entity_projection_child_begin(vita_blit_sample) : 0;\n" + call + "\n"
            f"        if (vita_blit_child) vita_entity_projection_end({stage}, vita_blit_child);")
    body = body.replace(ret,
        "    if (vita_blit_sample) vita_entity_projection_end(VITA_ENTITY_BLIT, vita_blit_sample);\n" + ret)
    return source[:start] + body + source[end:]


def specialize_entity_keyed_span(source):
    signature = "void fn_005b2b5d(X86 *RECOMP_CTX c) {"
    start = source.index(signature)
    end = source.index("\n}", start)
    body = source[start:end]
    loop = "L_005b2b6e: ;\n"
    edge = "    if (!c->eflags_zf) { RECOMP_BACKEDGE(c); goto L_005b2b6e; }"
    if body.count(loop) != 1 or body.count(edge) != 1:
        raise ValueError("unexpected translated entity span")
    body = body.replace(loop, loop + "    if (copy_entity_keyed_span(c)) goto vita_entity_keyed_edge;\n")
    body = body.replace(edge, "vita_entity_keyed_edge: ;\n" + edge)
    return source[:start] + body + source[end:]


def main(gen_dir, output_dir):
    files = {}
    for chunk in sorted(gen_dir.glob("chunk_*.c")):
        source = chunk.read_text()
        headers = set()
        for address, label, continuation, helper in PATCHES:
            if f"void fn_{address}(X86 *RECOMP_CTX c) {{" not in source:
                continue
            if address in files:
                raise ValueError(f"duplicate translated raster routine {address}")
            source = specialize(source, address, label, continuation, helper)
            files[address] = chunk
            if address == "005a2020":
                headers.add("palette_span.h")
            if address == "005a2790":
                source = specialize_opaque_copy(source)
                headers.add("opaque_sprite_row.h")
                row_entry = "L_005a2902: ;\n"
                row_branch = "    if (!c->eflags_zf) { RECOMP_BACKEDGE(c); goto L_005a2902; }"
                if source.count(row_entry) != 1 or source.count(row_branch) != 1:
                    raise ValueError("unexpected translated keyed row loop at 005a2902")
                source = source.replace(row_entry, row_entry +
                    "    if (vita_copy_keyed_sprite_rows(c)) goto vita_keyed_rows_done;\n")
                source = source.replace(row_branch, "vita_keyed_rows_done: ;\n" + row_branch)
                source = trace_projection_raster(source)
                headers.add("keyed_sprite_rows.h")
                headers.add("entity_projection_trace.h")
        search_body = "static void body_0053f8a0(X86 *RECOMP_CTX c, uint32_t entry_) {"
        if search_body in source:
            if "0053f8a0" in files or source.count(search_body) != 1:
                raise ValueError("duplicate translated search routine")
            source = source.replace(search_body, search_body +
                "\n    const int crate_landing = entry_ == 0 && vita_use_crate_landing_search(c);")
            outer_entry = "L_0053fa50: ;\n"
            entry = "L_0053fa80: ;\n"
            compare = "    {   /* 0053fabd CMP EDX,ECX */\n"
            if any(source.count(marker) != 1 for marker in (outer_entry, entry, compare)):
                raise ValueError("unexpected translated search column at 0053fa80")
            source = source.replace(outer_entry, outer_entry +
                "    if (vita_copy_search_column_strip(c)) goto vita_search_column_cmp;\n")
            source = source.replace(entry, entry +
                "    if (vita_copy_search_column_poll_slice(c, crate_landing) || vita_copy_search_column(c))\n"
                "        goto vita_search_column_cmp;\n")
            source = source.replace(compare, "vita_search_column_cmp: ;\n" + compare)
            files["0053f8a0"] = chunk
            headers.add("search_column_poll_slice.h")
            room_entry = "L_0053fb20: ;\n"
            room_compare = "    {   /* 0053fb68 CMP EDX,dword ptr [ESP + 0x20] */\n"
            if source.count(room_entry) != 1 or source.count(room_compare) != 1:
                raise ValueError("unexpected translated room mask loop at 0053fb20")
            source = source.replace(room_entry, room_entry +
                "    if (vita_build_search_room_bits(c, crate_landing)) goto vita_search_room_cmp;\n")
            source = source.replace(room_compare, "vita_search_room_cmp: ;\n" + room_compare)
            headers.add("search_room_span.h")
            terrain_cuts = (
                (0, "    {   /* 0053fa3d CMP dword ptr [EBX + 0x5e0],EDI */\n"),
                (1, "L_0053fae6: ;\n"),
                (2, "L_0053fc08: ;\n"),
                (3, "L_0053fdec: ;\n"),
                (4, "    if (c->eflags_sf) { goto L_0053fe82; }  /* 0053fe45 JS 0x0053fe82 */\n"),
                (5, "L_0053fe82: ;\n"),
                (5, "L_0053fea7: ;\n"),
            )
            for cut, marker in terrain_cuts:
                if source.count(marker) != 1:
                    raise ValueError(f"unexpected translated terrain phase {marker.strip()}")
                trace = f"    if (vita_terrain_phase_capture) vita_trace_terrain_phase(c, {cut});\n"
                insertion = marker + trace if marker.startswith("L_") else trace + marker
                source = source.replace(marker, insertion)
            for slot, return_pc in enumerate(("53fdf9", "53fe0e", "53fe2b")):
                push = f"        c->r[4] -= 4; wr32(c->r[4], 0x{return_pc}u);\n"
                dispatch = (
                    "if (t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE "
                    "&& !recomp_frame_watch) recomp_shim_call(c, t_); else recomp_call(c, t_);\n"
                )
                original = push + "        " + dispatch
                if source.count(original) != 1:
                    raise ValueError(f"unexpected translated search call returning to {return_pc}")
                source = source.replace(original, push +
                    "        if (vita_terrain_phase_capture)\n"
                    f"            vita_trace_terrain_tail_call(c, t_, 0x{return_pc}u, {slot});\n"
                    "        else " + dispatch)
            pick_entry = "L_0053fe54: ;\n"
            pick_compare = "    {   /* 0053fe6b CMP EAX,EBP */\n"
            if source.count(pick_entry) != 1 or source.count(pick_compare) != 1:
                raise ValueError("unexpected translated terrain selection loop at 0053fe54")
            source = source.replace(pick_entry, pick_entry +
                "    if (vita_skip_search_pick_bytes(c)) goto vita_search_pick_cmp;\n")
            source = source.replace(pick_compare, "vita_search_pick_cmp: ;\n" + pick_compare)
            for entry, clearing in (("0053fd11", 0), ("0053fd44", 1)):
                marker = f"L_{entry}: ;\n"
                if source.count(marker) != 1:
                    raise ValueError(f"unexpected translated exclusion loop at {entry}")
                source = source.replace(marker, marker +
                    "    if (vita_search_exclusion_bytes && !recomp_frame_watch)\n"
                    f"        vita_skip_search_exclusion_bytes(c, {clearing}, vita_search_exclusion_bytes);\n")
            headers.add("search_room_pick.h")
        # Keep the original frontend modes for boot. Only the gameplay mode
        # appears in the resolution picker, including on a fresh profile.
        if "void fn_004c8440(" in source:
            for offset, address, axis in (("30", "004c8551", "WIDTH"),
                                          ("34", "004c857b", "HEIGHT")):
                original = (f"    wr32((c->r[6] + 0x{offset}u), (uint32_t)(c->r[0]));"
                            f"  /* {address} MOV dword ptr [ESI + 0x{offset}],EAX */")
                if source.count(original) != 1:
                    raise ValueError(f"unexpected translated display default at {address}")
                source = source.replace(original, original.replace(
                    "(uint32_t)(c->r[0])", f"VITA_ASPECT_PROBE ? VITA_GAME_{axis} : c->r[0]"))
            headers.add("display_mode.h")
        if "void fn_0054bfd0(" in source:
            trajectory_call = (
                "    {   /* 0054c0ed CALL 0x0054be20 */\n"
                "        c->r[4] -= 4; wr32(c->r[4], 0x54c0f2u);\n"
                "        CALL_FN(0054be20);\n"
                "    }\n"
            )
            if source.count(trajectory_call) != 1:
                raise ValueError("unexpected translated trajectory call at 0054c0ed")
            source = source.replace(trajectory_call, trajectory_call.replace(
                "        CALL_FN(0054be20);",
                "        if (!vita_try_ai_native_trajectory(c)) CALL_FN(0054be20);"))
            headers.add("ai_native_trajectory.h")

        resolution_limits = (
            ("004c85ab CMP ECX,0x1e0", 1, 0),
            ("004cb94c CMP ESI,0x1e0", 6, 3),
        )
        for instruction, height, width in resolution_limits:
            site = f"    {{   /* {instruction} */\n"
            if site not in source:
                continue
            original = site + f"        uint32_t a_ = c->r[{height}], b_ = 0x1e0u;\n"
            if source.count(original) != 1:
                raise ValueError(f"unexpected translated display check at {instruction}")
            replacement = f"        uint32_t a_ = c->r[{height}], b_ = 0x1e0u;\n"
            if instruction.startswith("004cb94c"):
                replacement += (
                    f"        if (VITA_ASPECT_PROBE && (c->r[{width}] != VITA_GAME_WIDTH || a_ != VITA_GAME_HEIGHT))\n"
                    "            goto L_004cb993;\n")
            replacement += (
                f"        if (VITA_ASPECT_PROBE && c->r[{width}] == VITA_GAME_WIDTH && a_ == VITA_GAME_HEIGHT)\n"
                "            b_ = VITA_GAME_HEIGHT;\n")
            source = source.replace(original, site + replacement)
            headers.add("display_mode.h")
        if "/* 0059edfc CALL 0x005a2020 */" in source:
            palette_call = (
                "    {   /* 0059edfc CALL 0x005a2020 */\n"
                "        c->r[4] -= 4; wr32(c->r[4], 0x59ee01u);\n"
            )
            unlock = "    {   /* 0059ee11 CALL EAX */\n        uint32_t t_ = c->r[0];\n"
            next_op = "    {   /* 0059ee13 XOR ESI,ESI */"
            shim_call = "    {   /* 0059d322 CALL EDX */\n        uint32_t t_ = c->r[2];\n"
            if any(source.count(marker) != 1 for marker in (palette_call, unlock, next_op, shim_call)):
                raise ValueError("unexpected indexed display call sequence")
            source = source.replace(palette_call, palette_call + "        vita_p8_capture(c);\n")
            source = source.replace(unlock, unlock + "        vita_p8_begin_unlock_call(c, t_);\n")
            source = source.replace(next_op, "    vita_p8_end_unlock_call();\n" + next_op)
            source = source.replace(shim_call, shim_call +
                "        if (t_ - GUEST_SHIM_BASE >= GUEST_SHIM_END - GUEST_SHIM_BASE)\n"
                "            vita_p8_end_unlock_call();\n")
            headers.add("indexed_present.h")
        if "void fn_00562f30(X86 *RECOMP_CTX c) {" in source:
            callback = (
                "    {   /* 00562f72 CALL EDX */\n"
                "        uint32_t t_ = c->r[2];\n"
                "        c->r[4] -= 4; wr32(c->r[4], 0x562f74u);\n"
                "        if (t_ - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && !recomp_frame_watch) "
                "recomp_shim_call(c, t_); else recomp_call(c, t_);\n"
                "    }"
            )
            if source.count(callback) != 1:
                raise ValueError("unexpected event callback at 00562f72")
            traced = callback.replace(
                "        c->r[4] -= 4;",
                "        const uint64_t start_ = vita_event_routes ? vita_event_callback_begin() : 0;\n"
                "        c->r[4] -= 4;"
            ).removesuffix("    }") + "        if (start_) vita_event_callback_end(start_, t_);\n    }"
            source = source.replace(callback, traced)
            headers.add("draw_site_trace.h")
        for address, expected, first_slot in MATCH_ROUTINES:
            if f"void fn_{address}(X86 *RECOMP_CTX c) {{" not in source:
                continue
            if address in files:
                raise ValueError(f"duplicate translated match routine {address}")
            source = trace_match_calls(source, address, expected, first_slot)
            if address == "00542350":
                source = "extern int vita_projection_call_trace;\n" + source
            headers.add("draw_site_trace.h")
            files[address] = chunk
            headers.add("match_call_trace.h")
        if "void fn_00534b40(X86 *RECOMP_CTX c) {" in source:
            source = trace_tick_routes(source)
        if "void fn_00572c80(X86 *RECOMP_CTX c) {" in source:
            if "00572c80" in files:
                raise ValueError("duplicate message frame routine")
            source = trace_message_transfers(source)
            headers.add("match_call_trace.h")
            files["00572c80"] = chunk
        if "void fn_0057d230(X86 *RECOMP_CTX c) {" in source:
            tail = "        c->eip = 0x57d23bu; recomp_jump(c, t_); return;"
            if "0057d230" in files or source.count(tail) != 1:
                raise ValueError("unexpected translated object forwarder")
            source = source.replace(tail,
                "        if (__atomic_load_n(&vita_focus_object_calls, __ATOMIC_RELAXED))\n"
                "            vita_object_tail_target(c, t_);\n" + tail)
            headers.add("match_call_trace.h")
            files["0057d230"] = chunk
        if "void fn_005501a0(X86 *RECOMP_CTX c) {" in source:
            call = "    {   /* 0055024a CALL 0x0054fe20 */"
            continuation = "    if (c->eflags_zf) { goto L_00550287; }"
            if "005501a0" in files or source.count(call) != 1 or source.count(continuation) != 1:
                raise ValueError("unexpected translated fire motion consumer")
            source = source.replace(call,
                "    if (vita_native_fire_motion_mode && c->r[R_EBX] >= GUEST_NULL_LIMIT &&\n"
                "            c->r[R_EBX] <= GUEST_SIZE - 0x50u &&\n"
                "            (rd32(c->r[R_EBX] + 0x48u) | rd32(c->r[R_EBX] + 0x4cu)) &&\n"
                "            vita_native_fire_motion_consumer(c)) goto L_native_fire_motion_done;\n" + call)
            source = source.replace(continuation, "L_native_fire_motion_done: ;\n" + continuation)
            headers.add("native_fire_motion_consumer.h")
            files["005501a0"] = chunk
        if "void fn_0054fe20(X86 *RECOMP_CTX c) {" in source:
            if "0054fe20" in files:
                raise ValueError("duplicate object update routine")
            source = ("extern int vita_object_mask_points;\n"
                      "extern uint32_t vita_object_mask_hits;\n" + trace_object_calls(source))
            headers.add("match_call_trace.h")
            headers.add("ai_mask_point.h")
            headers.add("object_repeat_span.h")
            files["0054fe20"] = chunk
        if "void fn_0054be20(X86 *RECOMP_CTX c) {" in source:
            if "0054be20" in files:
                raise ValueError("duplicate AI division routine")
            source = specialize_ai_division(source)
            source = trace_ai_indirect(source)
            source = specialize_ai_drop_mask(source)
            source = specialize_ai_mask_points(source)
            source = specialize_ai_collision_neighborhood(source)
            source = (
                '#define VITA_AI_COLLISION_TRANSLATION\n'
                '#include "' + (Path(__file__).resolve().parent / "ai_collision_dispatch.h").as_posix()
                + '"\n' + source
            )
            headers.add("match_call_trace.h")
            files["0054be20"] = chunk
            headers.add("guest_division.h")
            headers.add("ai_mask_point.h")
            headers.add("ai_drop_mask.h")
        if "void fn_0054dc40(X86 *RECOMP_CTX c) {" in source:
            if "0054dc40" in files:
                raise ValueError("duplicate AI drop path routine")
            source = specialize_ai_drop_path_mask(source)
            headers.add("ai_drop_path_mask.h")
            files["0054dc40"] = chunk
        if "void fn_005b2b5d(X86 *RECOMP_CTX c) {" in source:
            source = specialize_entity_keyed_span(source)
            headers.add("entity_keyed_span.h")
        if "void fn_0056b080(X86 *RECOMP_CTX c) {" in source:
            if "0056b080" in files:
                raise ValueError("duplicate entity projection")
            source = trace_entity_blit(trace_entity_projection(source))
            headers.add("entity_projection_trace.h")
            files["0056b080"] = chunk
        if "void fn_005d7890(X86 *RECOMP_CTX c) {" in source:
            if "005d7890" in files:
                raise ValueError("duplicate projection sort")
            source = specialize_projection_sort(source)
            headers.add("projection_sort.h")
            files["005d7890"] = chunk
        if not headers:
            continue
        output = output_dir / ("vita_" + chunk.name)
        directory = Path(__file__).resolve().parent
        if "const int vita_tail_call = vita_tick_tail_sites;" in source:
            source = ("extern int vita_tick_tail_sites;\n"
                      "extern uint64_t vita_tick_tail_begin(void);\n" + source)
        source = "".join(f'#include "{(directory / header).as_posix()}"\n'
                         for header in sorted(headers)) + source
        if not output.exists() or output.read_text() != source:
            output.write_text(source)
        print(f"{chunk}|{output}")
    if len(files) != len(PATCHES) + len(MATCH_ROUTINES) + 9:
        raise ValueError("the pinned translation is missing a Vita probe routine")


if __name__ == "__main__":
    main(*(Path(argument) for argument in sys.argv[1:]))
