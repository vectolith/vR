# PSP Emulator Development

## Current status

The PSP CPU work is an early Allegrex/MIPS interpreter foundation. It is not a complete PSP emulator and cannot boot or run PSP games.

The interpreter is currently linked into the Android native runtime build and can execute against the PSP memory map. A bounded ELF32 little-endian MIPS loader validates PT_LOAD segments, maps them into guest memory, zeroes BSS, and verifies that the entry point lies in an executable segment. A module loader adds PRX-style rebasing, dynamic relocations from DT_REL and DT_RELA (R_MIPS_32, 26, HI16/LO16 pairing, 16 and GPREL16) and import stub installation; the stub is a four-instruction syscall trampoline that dispatches into the HLE kernel and is proven by executing it on the interpreter. Import resolution by NID and .lib.stub scanning are still to come. A PBP container parser now validates the eight section offsets and exposes bounded spans for PARAM.SFO, artwork/audio metadata, DATA.PSP, and DATA.PSAR. A read-only ISO9660 image reader validates the primary volume descriptor and supports bounded, case-insensitive nested directory/file lookup over a caller-owned memory image. This is a parser/test foundation, not yet a streaming or SAF-backed UMD mount; large disc images need a random-access storage adapter. A PARAM.SFO parser validates the index/key/data tables and exposes bounded string and binary entry views for metadata such as TITLE. A narrow integration loader can pass a raw ELF32 MIPS payload from DATA.PSP into the ELF loader and execute its entry instruction in the current CPU/memory test harness. This is only an unencrypted raw-ELF homebrew path; it does not support encrypted/compressed PRX payloads, relocations, module startup, or HLE. Its host-native tests are built from the repository root:

```bash
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel
ctest --test-dir build/native --output-on-failure
```

## Implemented instruction subset

- Integer arithmetic: ADD, ADDI, ADDU, ADDIU, SUB, SUBU, MULT, MULTU, DIV, DIVU.
- HI/LO transfer: MFHI, MTHI, MFLO, MTLO; conditional moves MOVZ and MOVN.
- Logical operations: AND, ANDI, OR, ORI, XOR, XORI, NOR.
- Shifts: SLL, SRL, SRA, SLLV, SRLV, SRAV.
- Comparisons: SLT, SLTU, SLTI, SLTIU.
- Control flow: J, JAL, JR, JALR, BEQ, BNE, BLEZ, BGTZ, BLTZ, BGEZ, BLTZAL, BGEZAL.
- Memory instructions: LB, LBU, LH, LHU, LW, SB, SH, SW.
- Memory map: 32 MiB main RAM, 2 MiB VRAM, 16 KiB scratchpad, and KSEG0/KSEG1 cached/uncached aliases; the CPU can execute and load/store through this bus.
- Register-zero enforcement, little-endian memory access, alignment/range faults, signed overflow faults, branch delay slots, and HI/LO multiply/divide operations.

## Not implemented

- Full Allegrex instruction coverage and PSP-specific extensions.
- Kirk key material. The PRX body is decrypted with AES-128-CBC when the emulator owner supplies a key file (see "Encrypted PRX" below); the keys themselves are console secrets that vR does not ship, and shipping them would not be legitimate. Without a key file an encrypted PRX or PBP is refused with a precise status instead of being reported as corrupt.
- The Kirk command layer above CBC: the tag-driven command set retail content uses (key scrambling, the various tag codes) is not modelled, so a body that is not plain AES-CBC under the supplied key does not decrypt. This is the reason no retail title runs.
- Module startup beyond the first entry call, and export resolution for a module that another module imports from.
- The computed-xor forms in the VFPU (see the VFPU section) and the exact
  rounding of a handful of conversions. Every documented opcode in the
  0x18/0x19/0x1B/0x1D/0x34/0x3C groups decodes to a named operation and
  executes, prefixes included.
- Memory-stick FAT attributes: SceIoStat's icon and attribute fields are
  filled from the host file, so the memory stick's own attribute bits are not
  reported. Free and total space are answered from the host filesystem.
- Any HLE entry point vR has not bound yet. A stub with no implementation
  returns unsupported and is counted rather than answering with an invented
  value.
- The media engine (MPEG-4/H.264 decode), audio output, a streaming UMD mount, save data, and networking.
- Game compatibility: no title has been run end to end.

Implemented and no longer on this list: complete exception delivery and ERET,
interrupts with the IntC enable mask, SYS_TIMER and its four alarms, MMIO
routing, the thread scheduler and its HLE service table (threads, semaphores,
mutexes, event flags, message pipes, cross-thread callbacks, alarms, VTIMERs,
sub-interrupt handlers, module queries), the virtual file system with directory
enumeration, stat and the mkdir/remove/rename namespace operations, DMA
channels, NID import binding for 51 services, PRX containers, and the graphics
engine backend's documented command set below, including lighting with
specular, dithering, bezier and spline patches, skinning, morph targets,
normals, and texture transfers.

## Graphics engine (GE)

`emulators/psp/ge` is a software GE backend: a display-list processor plus a
rasterizer that writes into the VRAM framebuffer. It is deliberately explicit
about what it does and does not cover.

Implemented:

- Display-list execution: NOP, VADDR, PRIM, JUMP, CALL, RET, END, FINISH,
  SIGNAL, and register writes for the supported state set. Anything outside the
  subset stops the list with a reported status and stop command instead of
  desynchronising silently.
- Primitives: points, lines, line strip, triangles, triangle strip, triangle
  fan, sprites.
- Vertex decoding against the hardware VTYPE layout: u8/u16/float texture
  coordinates, 5650/5551/4444/8888 colours, 8-bit, s16 12.4, and float
  positions. Layouts that need normals, bone weights, or morph targets are
  reported unsupported.
- Indexed vertex streams: u8 and u16 index arrays addressed by IADDR, with the
  index cursor advancing exactly like the hardware's.
- The vertex transform unit: world, view, projection, and texture matrices
  streamed 24-bit float per word, viewport scale/centre registers, and the
  model to screen-space projection including back-face w rejection. VTYPE bit 23
  selects through-mode (screen-space vertices) or transform-mode.
- Rasterisation with scissor, depth test against the 16-bit z buffer, min/max z
  clamping, alpha test, alpha blending (source/destination/fixed factors with
  add, subtract, min, max, and abs-difference operations), flat and Gouraud
  shading, and perspective-correct texture coordinates.
- Framebuffer formats 5650, 5551, 4444, and 8888; textures 5650, 5551, 4444,
  8888, CLUT4, and CLUT8 with the GE texture functions (modulate, decal, blend,
  replace), repeat/clamp/mirror wrapping, nearest and bilinear filtering, and
      both linear and 16-byte/8-row swizzled layouts, plus DXT1, DXT3, and DXT5
      block-compressed textures (four-colour, three-colour plus transparent, and
      interpolated alpha modes).
        - Fog: FogEnable, Fog1 near/far endpoints, Fog2 slope and offset, and FogColor.
          The fragment colour is mixed toward the fog colour linearly in window depth
          between the Fog1 endpoints; Fog2 is decoded and exposed on the state but does
          not alter the factor.
        - Lighting: LightingEnable, LightEnable0-3, LightType0-3, the four light
          parameter blocks (position LX/LY/LZ, direction LDX/LDY/LDZ, attenuation
          LKA/LKB/LKC, specular exponent LKS, spot cutoff LKO, and the LAC/LDC/LSC
          colours), MaterialUpdate and the material colour registers, MaterialAlpha,
          MaterialSpecularCoef, AmbientColor/AmbientAlpha, LightMode, and ReverseNormal.
          Normals decode from VTYPE for 8-bit, 16-bit, and float layouts. Shading is
          per vertex in world space: emissive, the global ambient term, and one ambient
          plus diffuse term per enabled light, with constant/linear/quadratic distance
          attenuation for point and spot lights and a cutoff plus exponent for spots.
          Specular lighting evaluates a Blinn-Phong highlight per light using the LKS
          exponent scaled by MaterialSpecularCoef, with the camera position recovered
          from the view matrix.
        - Vertex layout: attributes are decoded byte-exactly in hardware order (bone
          weights, texcoords, colour, normal, position), each aligned to its own size,
          with the record padded to the widest alignment. Eight-bit normals cost three
          bytes, not a word. Every combination of valid formats agrees with the hardware
          size and alignment tables, including a 8888 colour followed by 16-bit
          positions, which strides to twelve bytes.
        - Vertex colour order: red is in the low bits, as the hardware stores it. A 565
          record's low five bits are red, and a 8888 colour is ABGR with its own alpha,
          not a forced opaque value.
        - Dithering: DitherEnable applies the 4x4 ordered matrix when writing 16-bit
          framebuffer formats (5650, 5551, 4444), in quarter-LSB units.
        - Bezier and spline patches: BEZIER and SPLINE decode the u/v patch counts,
          read 16 control vertices per patch, and tessellate with PatchDivision using
          Bernstein weights for bezier and the uniform cubic B-spline basis for spline.
        - Skinning: up to 8 bone matrices streamed through BoneMatrixNumber/BoneMatrixData,
          blended per vertex by its weights and applied before the world transform to
          both position and normal.
        - Morph targets: MorphWeight0-7, with the vertex record carrying morph_count
          complete vertices back to back; positions, normals, texcoords, and colours
          are blended by weight.
        - GE texture transfers: TransferSrc/SrcW/Dst/DstW/SrcPos/DstPos/Size/Start copy
          blocks inside VRAM at 32, 24, 16, and 8-bit widths.

## Privileged core, interrupts, and timers

    - COP0: Status (IE, EXL, IM), Cause (ExcCode and BD), EPC, BadVAddr, Count and
      Compare are modelled and reachable through MFC0/MTC0. Interrupts, address
      errors, syscall, breakpoint, reserved instruction and overflow all deliver to
      the general exception vector 0x80000080 with EPC and Cause set. ERET restores
      EPC and clears EXL.
    - Interrupts are sampled at the instruction boundary. Status.IM gates the low
      eight lines; the IntC enable mask gates the rest, which is what a handler
      registration does. A taken interrupt clears the pending mask and jumps to the
      vector.
    - SYS_TIMER runs at 1 MHz and wraps at 2^32, with the 64-bit wide view available
      to HLE. The four alarm timers compare against the clock, raise their own
      interrupt line, and reschedule from the deadline so long advances do not drift.
      The timer block answers MMIO reads and writes at 0xBC600000 and 0xBC800000;
      the CPU routes bus misses there before reporting an unhandled access.
    - The exception vector page at 0x80000000 is mapped to a dedicated 64 KiB region.
      Its physical alias is not main RAM, so without this page a kernel could not
      install a handler at all.

## Kernel and HLE services

The HLE layer owns the thread table, the emulated clock, display state, the
synchronisation objects, the user memory partition, the module registry, the
virtual file system, and the service table. Threads carry a full context (GPRs,
PC, HI/LO), start dormant, and are selected lowest-priority-value first.

Contexts really switch. The CPU stores the outgoing context before it dispatches
a syscall and reloads from the new thread whenever the kernel's context
generation changed, so a guest blocks in one thread and resumes in another
without the interpreter knowing anything about threading. Scheduling points are
the syscall boundary, a timer expiry, and starting a thread that outranks the
caller. A synchronisation wait that reaches its deadline wakes its thread with a
timeout code in v0; a delay or sleep wakes with success.

Semaphores hand their count directly to a queued waiter instead of bouncing it
through the counter, so a max_count of 1 stays a gate. Mutexes are non-recursive
and refuse a relock by their owner rather than deadlocking. Event flags support
OR and AND waits with an optional clear-on-wake, and the mask and mode belong to
the wait, not the object. Deleting an object releases its waiters with a
not-found code instead of leaking them.

The memory partition is a first-fit allocator with 16-byte minimum alignment and
neighbour coalescing on free. The module registry tracks load, start, stop and
unload; mapping and relocation stay with the ELF loader, and a running module
cannot be unloaded.

The virtual file system is backed by a host directory. Guest paths resolve under
the mounted root and anything with a ".." component, a drive colon, or an empty
name is refused rather than clamped, so a guest cannot walk out of its mount.
Open, close, read, write, seek and size are implemented with real stdio handles.

Services are addressed by vR's own ABI numbers, kept deliberately separate from
Sony syscall numbers so no fabricated Sony constants live in the tree. Outcomes
the three modelled Allegrex errors cannot express use vR extension codes in the
0x8002FF range, documented as such. Any unlisted number returns a documented
unsupported error and is counted, so a guest can branch on it.

The acceptance test for this layer is tests/native/psp_acceptance_tests.cpp: a
hand-assembled guest program creates a semaphore, spawns a worker thread, starts
it, and waits; the worker opens a file through the VFS, reads it into guest
memory, closes it, signals the semaphore and exits. Every step after reset runs
as a syscall instruction on the interpreter.

## VFPU

The register file holds the 128 S registers, the eight 4x4 matrix views, the
control registers, and the condition flag. Arithmetic covers vector
add/sub/mul/div/min/max, neg/abs/sqrt/rcp/rsq, scale, move, zero/one, dot and
homogeneous dot, 4x4 matrix multiply, identity and zero, float/integer
conversions including truncating conversion, the Allegrex constant table, and
conditional moves.

The 0x34 conversion group executes too: vsbn and vwbn exponent rewrites, vsbz
and vlgb, vsrt1-4, vbfy1/2, vocp/vsocp, vsgn, vfad, vavg, the vf2h/vh2f pair,
vc2i, vs2i, vi2uc/vi2c/vi2us/vi2s, and the vrnds/vrndi/vrndf1/vrndf2 generator.
The 0x3C matrix group runs vcrsp.t and vqmul.q through one opcode split by
vector size, and vrot drives each rotation row from its five-bit immediate.

COP2 is wired for MFC2/MTC2/CFC2/CTC2, so guest code can move words between the
GPRs and the VFPU file. vmtvc/vmfvc move whole quads between a vector register and the 16-word control file, one low byte per lane; the rest of the
decoded space executes.

## Disc images

ISO9660 and PBP read through a block-source interface. CSO/CISO images are
supported as a wrapper around any block source: the header and index table are
validated, uncompressed blocks are read directly, and compressed blocks are
inflated with raw deflate. One block is cached, so sequential reads decompress
once per block.

## Runtime integration

The shared runtime exposes a versioned C ABI for core registration, enumeration,
and session lifecycle. The PSP core is still not registered as a playable core:
it lacks PRX decryption and module startup, the media engine, audio, and UMD
mounting. The VFPU decodes and executes, and imports resolve by NID against a
built-in table. A mock core exercises the registry and session
state machine in host-native tests.

## Correctness requirements

Extend instruction coverage with reference-derived test vectors and tests for each instruction's operand, result, flags/exceptions, and PC behavior. Add property tests for register zero, arithmetic wrap/overflow, memory alignment, and branch-delay behavior. Do not connect a title-launch UI to this component until the full required machine and system-service paths exist.

## Integration direction

PPSSPP is a potential upstream PSP implementation, but it is not currently vendored or linked. Before adopting it, pin an exact upstream revision and complete the GPL-2.0-or-later and dependency-license review. The project must explicitly choose a license/distribution model compatible with the integration.
