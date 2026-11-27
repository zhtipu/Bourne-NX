# codegen-post

Post-codegen steps of sa2-nx's "optimised" flavour that work on any ReXGlue port (copied 2026-11-03 from
shank2-xbox\tools\sa2-nx\tools). Run in this order on a generated tree (Bourne: port_opt\generated\default):

1. `pch_no_volatile.py <gen>/<game>_pch.h`: guest loads/stores without volatile (masseffect-nx: +15-20 % fps).
2. `loop_barriers.py <gen>`: REQUIRED with 1: a compiler barrier at loop headers, so polling loops still re-read
   memory (GCC on the console otherwise hoists the load and spins forever).
3. `float_loads.py --gen <gen>`: single-precision loads swapped in the vector unit on AArch64.
4. `loop_locals.py --gen <gen>`: ctx registers of call-free loops as locals.
5. `leaf_locals.py --gen <gen>`: ctx registers of leaf functions with loops as locals.

Each is idempotent and documents its own switch back (a compile-time macro).

Round 2 (2026-11-03), SA2's order, all before float_loads / loop_locals / leaf_locals:
- after loop_barriers: `pch_cold_traps.py <gen>/<game>_pch.h`, `guest_cas.py --gen`, `flush_mode_flow.py --redo --gen <gen> --sources <port>/src <sdk>/src --tomls <port>`,
  `vec_byteswap.py --gen`, `pch_neon_shuffles.py <gen>/<game>_pch.h`, `ro_constants.py --gen <gen> --image <image dump> --xex <default.xex>`.
