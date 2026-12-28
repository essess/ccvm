# ccvm editor

C3 + raylib/raygui DAG editor for ccvm (dark theme).

The editor edits a directed acyclic graph of ccvm nodes, compiles it through the
C builder (`builder/ccvm_build.c`), and runs the resulting `.bb` blob on the C VM
(`vm/ccvm.c`). **The C VM is the golden execution engine**: the editor links
`vm/ccvm.c` and `builder/ccvm_build.c` directly and drives node-by-node stepping
through the VM's `CCVM_ENABLE_HOOKS` step API (no second evaluator is
implemented in the editor).

## Setup / build / run

```sh
cd tools/editor
c3c build editor
./build/editor [graph.json] [scenario.csv]
```

`lib/raylib6.c3l` is committed to the repository (raylib 6 + raygui 5 bindings and
prebuilt libraries for the supported targets). If you ever need to refresh it,
run `c3c vendor-fetch raylib6` in `tools/editor` and re-check what changed.

Requirements: C3 compiler (`c3c`) and a C compiler for the `c-sources` in
`project.json` (`../../vm/ccvm.c`, `../../builder/ccvm_build.c`). `project.json`
sets `"cflags": "-DCCVM_ENABLE_HOOKS"` so the editor build has the VM step API;
embedded builds remain hook-free (see `vm/README.md`).

The bundled font is `assets/DejaVuSansMono.ttf` (license:
`assets/DejaVuSans-LICENSE.txt`). At startup the editor looks for:

1. `assets/DejaVuSansMono.ttf`
2. `tools/editor/assets/DejaVuSansMono.ttf`
3. `../assets/DejaVuSansMono.ttf`
4. `/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf`

If none is found it falls back to raylib's default font.

To make the built app self-contained, copy the font next to the binary:

```sh
mkdir -p build/assets && cp assets/DejaVuSansMono.ttf assets/DejaVuSans-LICENSE.txt build/assets/
```

## Tests

```sh
cd tools/editor
c3c test        # or: make test-editor (from repo root)
```

`test/editor_test.c3` (25 tests) covers:

- graph node/link creation, self-link rejection, graph label ownership
- JSON round-trip, label escaping, sparse node-id port remapping, malformed JSON, Table1D/p2 round-trip
- compile bridge (file + blob), cycle compile failure and error text, save failure
- builder debug metadata (node tags/slots/pcs, inputs, outputs)
- VM full eval vs resumable step eval (slots and state compared over 4 evals)
- VM execution of passthrough, Scale, MinHold, i32/u32/bit ops, comparisons, Pulse
  count, and Table1D (including a stateful node in the same graph)
- all 49 example graphs in `examples/` (one per menu item) load, validate cleanly, compile, load into the VM and evaluate without invalid outputs

`test/editor_logic_test.c3` (25 tests) exercises the `Editor` state machine
headlessly through `Editor.init_logic()` (no raylib window/font needed):

- step order and per-node evaluated gating (`= ?`), passive Input/Const/Output
- reset and parameter-edit no-trickle behavior
- undo/redo and copy/paste
- picker navigation/invalid dir handling and compile-path picker flow
- graph save/load via the picker, scenario CSV directives (`# graph:`, `# dt_us:`) and full u32 `dt_us` range, scenario stepping and row display, loading a graph unloads the scenario, elapsed-time accumulation/formatting/reset, VM state text
- value/port formatting, status-panel metrics and status truncation
- VM node info (slot/type/state range/channel id) for Input/Output/computed nodes
- Run/Pause (`toggle_run`) behavior and kind classification

The C test suite (`make test-c`, `make test-hooks`, `make test-threaded`,
`make test-unchecked`, `make test-asan`) also covers the VM step API, all u32
VM opcodes, builder debug metadata (including `INIT_STATE` pc mapping), builder
O2 const_i32 CSE fix, Q16.16 LPF `dt_us`/`tau_us` behavior, `init` state latching, and
table + state_init emission. The fuzz targets cover the hook-enabled step API
and builder debug metadata (see `fuzz/README.md`).

## Controls

Top bar buttons: `Run`/`Pause`, `Run Once`, `Step`, `Reset`, `Redraw`, `Compile`, `Save`,
`Load`, `Scenario`, `Undo`, `Redo`, `dt_us` field (default `10000` µs = 10 ms, full u32 range).

Canvas:

- **Pan:** Space + Left Mouse drag, or Middle Mouse drag
- **Zoom:** mouse wheel (zooms toward the cursor)
- **Select/drag node:** Left Mouse (nodes are hit-tested topmost first; drag
  creates one undo snapshot when movement actually starts)
- **Link:** drag from an output port to an input port. An input has a single
  driver: dropping a new link on a connected input replaces the old link. An
  output may fan out to many inputs. Self-links are rejected.
- **Select link:** Left Mouse on a wire (bezier hit-test matches the drawn wire)
- **Add node:** Right Mouse on canvas opens the add-node menu (3 columns, all 49
  typeless node kinds; the menu height adapts to the window height)
- **Delete:** Delete/Backspace deletes the selected node or selected link
- **Redraw / auto-layout:** `R` or Redraw button (layered layout, fit and
  centered in the visible canvas)
- **Home:** center the graph in the visible canvas
- **F:** focus the selected node
- **Param edit:** click any parameter row in the Inspector to edit it as text
  (Enter commits, Esc cancels); fractional input is coerced to the nearest
  representable fixed-point value. `+`/`-` keys still adjust `param0` by a
  type-appropriate step.
- **Undo / Redo:** `Ctrl+Z` / `Ctrl+Y`, or Undo/Redo buttons (up to 64 snapshots)
- **Copy / Paste / Duplicate:** `Ctrl+C` / `Ctrl+V` / `Ctrl+D`
- **Run Once:** `V` or the Run Once button. Resets the graph/VM state
  (`ccvm_init`) and performs exactly one complete VM eval pass.
- **Compile:** `C` or Compile button. Every compile opens the file picker
  (title `Compile to .bb`) to choose the destination. The first time it starts
  in the editor's startup working directory with name `out.bb`; after a
  successful write, the last written directory and filename are retained and
  pre-filled next time. Existing files are overwritten silently (no warning).
  Alongside the `.bb`, the editor writes an editor graph JSON with the same
  basename (e.g. `/tmp/out.bb` → `/tmp/out.json`). That JSON is accepted by
  `tools/build/ccvmtool compile <file.json> -o <out.bb>` and produces a
  byte-identical `.bb`.
- **Save picker / Load picker:** `S` / `L`
- **Elapsed time overlay:** lower-left overlay shows `elapsed h:m:s:ms:us` (semi-opaque background over the canvas). It accumulates the `dt_us` of every completed eval (Run/Run Once frames and each completed Step cycle) and resets to zero on Reset, graph load, or loading a new scenario.
- **Inspector scrolling:** mouse wheel or right-hand scrollbar
- **Resize sidebar:** drag the vertical divider between the canvas and the
  right sidebar (Inspector + Status) left/right; sidebar width is clamped to
  360..(screen width - 300)
- **Resize Inspector / Status heights:** drag the horizontal divider between
  the Inspector and Status panels up/down (Inspector keeps at least 160 px,
  Status at least 90 px)
- **Esc:** closes the add-node menu, picker, text-edit fields, or cancels a dt_us/parameter edit

## Architecture / source map

| File | Responsibility |
|---|---|
| `src/main.c3` | Window setup (resizable), CLI args, per-frame loop inside `@pool()` (resets temp allocations each frame), calls `Editor.update()` / `Editor.draw()` |
| `src/editor/editor.c3` | `Editor` state; canvas drawing (nodes with title band, zoom-scaled clipped text); raygui top bar; resizable right sidebar (Inspector above Status); add-node menu; file picker; mouse/keyboard handling; VM compile/run/node-step; undo/redo; clipboard; validation display. `Editor.init_logic()` initializes non-UI state for headless tests; `Editor.init()` adds raygui style, font loading and the demo graph |
| `src/graph/graph.c3` | `Graph`/`Node`/`Port`/`Link` types, `NodeKind`, add/remove node, add/remove link, layered `auto_layout()`; owns node label strings |
| `src/compile_bridge.c3` | Graph -> ccvm builder: topological emit at builder O0, node tags/names for debug metadata, unconnected inputs become const 0, cycle detection, error capture (`compile_error()`), `.bb` file and in-memory blob emit |
| `src/io_json.c3` | Graph JSON save/load (string escaping, port-index links, sparse id remap); `graph_to_json` / `load_graph_from_json` used by undo too |
| `src/validate.c3` | Validation issues: unconnected inputs, cycles, self-links, dangling links, duplicate drivers |
| `test/editor_test.c3` | C3 unit/integration tests (graph/JSON/bridge/VM/example graphs) |
| `test/editor_logic_test.c3` | Headless `Editor` behavior tests via `Editor.init_logic()` |
| `examples/` | 49 automotive example graphs (one per menu node kind) + 49 scenarios + `examples/README.md` table |
| `assets/DejaVuSansMono.ttf` + `assets/DejaVuSans-LICENSE.txt` | Bundled mono font + license |

The C dependencies:
- `vm/ccvm.h` / `vm/ccvm.c` — C VM, with `CCVM_ENABLE_HOOKS` providing:
  - `ccvm_eval_begin(vm, dt_us)` / `ccvm_eval_step(vm)` /
    `ccvm_eval_abort(vm)`
  - `ccvm_get_slot_bits(vm, slot)` / `ccvm_get_state_bits(vm, index)`
  - existing observe-only `ccvm_hooks_t` callbacks
- `builder/ccvm_build.h` / `builder/ccvm_build.c` — builder, with
  `ccvm_build_set_tag()` and `ccvm_build_get_debug()` returning per-node
  `{tag, slot, state_base, state_words, out_type, pc}` plus input/output
  descriptors for the emitted blob.

## Graph model

- `Node`: `id`, `kind`, `label` (owned copy), `x`, `y`, `w`, `h`,
  `inputs: List{PortId}`, `outputs: List{PortId}`, `param0`, `param1`,
  `param2`, `table_x[8]`, `table_y[8]`, `table_count`, `flags`, `rank`.
- `Link`: `id`, `from_node`, `from_port`, `to_node`, `to_port`.
- Node width is fixed at 300 world units; height is `56 + rows * 40` where
  `rows = max(inputs, outputs, 1)`. Ports are spaced 40 world units apart,
  starting at `y + 56` (leaving a 24-unit gap below the 32-unit title band).
- Each node draws a title band (32 world units tall) with a distinct header
  color, the node label on the left, and the node output value on the right.
  All node text scales with the canvas zoom and is scissored to the node/title
  band so it cannot paint over adjacent nodes at low zoom.
- Labels are copied into the graph allocator and freed when a node is removed
  or the graph is freed.

### Node kinds, params, flags

The RMB menu exposes **typeless** nodes: there is one `Const`, one `Add`, one `Div`, etc.
Only `Const` and `Input` carry an authored type (`fx16` = Q16.16 (default), `fx8` = Q24.8, `fx24` = Q8.24, `i32`, `u32`, cycled with the Inspector `type:` button); every other node's type is inferred by the compiler (`compile_bridge.c3`) and the generated `.bb` uses the appropriate typed VM opcode + casts. Fixed-point presets are static per value (no runtime-dynamic scales).

| Node | Inputs | Output | Params / behavior |
|---|---|---|---|
| Input | - | out | `param0` = value (scenario-driven); authored type `fx16`/`fx8`/`fx24`/`i32`/`u32` (default `fx16`) |
| Output | in | - | resolved source type recorded in output descriptor metadata |
| Const | - | out | `param0` = value; authored type `fx16`/`fx8`/`fx24`/`i32`/`u32` (default `fx16`) |
| Add/Sub/Mul/Div/Mod/Min/Max | a, b | out | both same int type -> i32/u32 op; otherwise FX (the operand with the larger fractional-bit count; integers enter as FX16; casts/aligned shifts inserted) |
| Neg/Abs | in | out | same type; int `Neg` lowers to `0 - x`; int `Abs` lowers via compare/mux |
| Clamp | in, lo, hi | out | all three same int type -> typed clamp; otherwise FX aligned to the largest fractional-bit count |
| Scale | in | out | `param0` = FX factor (default 1); input cast to FX |
| InRange | x, lo, hi | out (bool) | inputs cast to FX |
| Mux | cond, a, b | out | returns `a` when `cond != 0`, else `b`; cond truthiness is raw bits != 0 |
| CmpEq/Ne/Lt/Le/Gt/Ge | a, b | out (bool) | same integer type -> typed compare (Eq/Lt native, rest lowered); otherwise FX compare after alignment |
| And/Or/Xor/Not | in(s) | out (bool) | truthiness (`bits != 0`, no casts needed) |
| Shl/Shr/BitAnd/BitOr/BitXor/BitNot | a, b / a | out | both u32 -> u32 (logical `Shr`), otherwise i32 |
| Table1D | x | out | `table_count` (2..8) points in `table_x[]`, `table_y[]`; Q16.16 linear interpolation |
| Hyst | in, init | out | `param0` = upper, `param1` = lower, `flags & 1` = polarity high (default on) |
| EdgeRise / EdgeFall | in, init | out | `init` = previous input state |
| DelayOn / DelayOff | in, init | out | `param0` = delay_us (default 100000), `init` = initial output |
| SrLatch | set, reset, init | out | `init` = initial output |
| Toggle | trig, set, reset, init | out | `init` = initial output |
| Changed | in | out | `param0` = threshold (default 1), `param1` = time_on_us (default 100000) |
| Flash | enable | out | `param0` = on_us, `param1` = off_us (default 100000/100000) |
| Pulse | trig | out | `param0` = on_us, `param1` = off_us (default 100000/100000), `param2` = count (default 1), `flags & 1` = retrigger, `flags & 2` = rising edge (default on) |
| LPF | in, init | out | **One-pole (first-order) low-pass filter** — the `_1P` in `LPF_1P` means one pole / one state word. `param0` = `tau_us` (default 100000), `init` = initial filtered value; per-eval alpha = 1 - exp(-dt_us / tau_us) in Q16.16 |
| Slew | in, init | out | `param0` = up per ms (FX), `param1` = down per ms (FX) (default 1/1), `init` = initial value |
| MinHold / MaxHold | in, reset, init | out | `init` = initial held value |
| Counter | inc, dec, reset, init | out (i32) | `init` = initial count |
| TimerMs | run, reset, init | out | `init` = initial elapsed ms |

#### Type inference and lowering

- `Const`/`Input` are the only typed sources. `Const` and `Input` Inspector rows show `type: fx16|fx8|fx24|i32|u32 (click to cycle)`. A 32-bit value is stored with `frac_bits` 16/8/24 respectively; the compiler aligns mixed FX operands by shifting to the larger fractional-bit count.
- Mixed-type numeric ops promote to FX (the FX operand with the larger fractional-bit count; integers enter as FX16) and the compiler inserts `I32_TO_FX` / `U32_TO_FX` casts plus `FX_SHL`/`FX_SHR` alignment. `MUL`/`DIV` use `FX_MUL_SHIFT`/`FX_DIV_SHIFT` with the resulting fractional-bit count in the instruction flags. `CLAMP`/comparisons/min/max align operands the same way. Stateful FX nodes and `Table1D` operate at FX16 and cast their FX inputs.
- Integer `u32` operations use the unsigned VM opcodes where signedness matters (`DIV_U32`, `MOD_U32`, `SHR_U32`, `CMP_LT_U32`, `CLAMP_U32`, `U32_TO_FX`, `FX_TO_U32`); add/sub/mul, left shift, bitwise ops and equality are bit-identical to the 32-bit ops.
- Comparison results are boolean values (`FX_ONE`/`0`, i.e. Q16.16 `1`/`0`) and can feed logic/stateful inputs.
- `Output` descriptor metadata records the resolved source type (`fx16`/`fx8`/`fx24`/`i32`/`u32`/`bool`), and the builder debug metadata carries the name, slot, state range and resolved type for every emitted node, input and output. The host can use this static mapping or `ccvm_find_input`/`ccvm_find_output` dynamically.
- Parameter values can be entered directly: click any parameter row in the Inspector to turn it into a text field; Enter commits, Esc cancels. Decimal input is parsed with integer arithmetic and rounded to the nearest representable value (`fx16`/`fx8`/`fx24` fixed-point or nearest integer for `i32`/`u32`). The `±1/±0.1` buttons are gone; the authored type button on `Const`/`Input` still cycles `fx16 → fx8 → fx24 → i32 → u32`.
- Legacy explicitly typed node kinds (`ConstI32`, `ConstU32`, `AddI32`, `AddU32`, `I32ToFX`, etc.) remain loadable from older JSON as explicit-typed nodes, but they are not shown in the RMB menu.

Integer-valued outputs are stored as raw 32-bit patterns in slots (same as the
VM). The editor displays `i32` outputs signed and `u32` outputs unsigned
(`0xFFFFFFFF` shows as `4294967295`). `Table1D` is the only table node
exposed because the builder has no `ccvm_build_table2d` API yet (bytecode/VM
support Table2D, but the builder cannot build one).

Note: node numeric params (`param0`/`param1`/`param2`) are stored as raw 32-bit
values: FX params use signed Q16.16 (range −32768..32767.99998), time/timeout
params are unsigned microseconds, and counts are raw integers. JSON stores these
raw 32-bit values as decimal integers.

**`init` inputs:** stateful nodes that hold a value/history have an `init` input.
On the first eval after `ccvm_init()` (i.e., after Reset, graph reload, or VM
re-init) the VM latches the `init` slot into the node's state; later evals
ignore `init` until the next reset. Wire a `Const` or an `Input` channel (so the
host can load the slot with `ccvm_set_input()` before the first eval). If `init`
is left unconnected, the node keeps its natural default (zero state, or the first
sample for MinHold/MaxHold). Event generators (`Flash`, `Pulse`, `Changed`)
start idle and do not have an `init` input.

**`LPF` (one-pole / first-order, `_1P` = one pole):** `param0` is the time constant `tau_us`. The VM computes a Q16.16
coefficient `alpha = ccvm_fx_lpf_alpha(tau_us, dt_us)` (approximating
`1 - exp(-dt_us / tau_us)` without libm/float) from the `dt_us` argument passed
to each `ccvm_eval()`, so its behavior is independent of eval rate (e.g. 100 kHz
vs 1 Hz produce the same response for the same elapsed time). `tau_us == 0`
means immediate; `dt_us == 0` does not advance the filter. LPF operates at FX16
(input cast to FX16, output FX16).

## Inspector details

When a node is selected, the Inspector shows a fixed layout so the panel does
not jump around when selecting different nodes (unused rows show a dim `-`):

- header rows: node label, `kind=<kind>`, `out = <value>`
- `slot=<n>  type=<fx16|fx8|fx24|i32|u32|bool>`
- `state: base=<n>  words=<n>` for stateful nodes (or `state: none`)
- `channel: '<name>'  slot=<n>` for `Input`/`Output` nodes, or
  `const: '<name>'  slot=<n>` for `Const`/`ConstI32` nodes (or `channel: -`)
- fixed param rows `param0` / `param1` / `param2` with `-1/+1/-.1/+.1`
  buttons when applicable
- fixed flags row (Hysteresis polarity, Pulse edge/retrigger)
- fixed state-detail row read from VM state words (`ccvm_get_state_bits`)
- fixed `Inputs:` block (4 rows): `port <- <source name> (slot <source slot>) = <value>` or
  `<- (unconnected)`
- fixed `Outputs:` block (1 row): `port -> slot <own slot> = <value>`
- `Table1D` table-points editor appears below the fixed sections

When no node is selected, the Inspector lists the VM size (`slots`, `state_words`)
and every I/O channel and constant mapping (`in 'name' slot=... fx16|fx8|fx24`,
`out 'name' slot=... fx16|fx8|fx24`, `const 'name' slot=... fx16|fx8|fx24`).

The builder debug metadata returned by `ccvm_build_get_debug()` carries the same
`name` strings for emitted nodes, inputs and outputs, so a host compiling with
the builder can statically map slots to names. Runtime dynamic lookup remains
available via `ccvm_find_input(prog, id)` / `ccvm_find_output(prog, id)` (ids are
the graph node ids stored in the blob I/O descriptors).

The slot/state/channel information comes from the builder's debug metadata and
the live values come from the VM (`ccvm_get_slot_bits` / `ccvm_get_state_bits`).

## Simulation / VM behavior

- **Run/Pause:** While running, one complete VM eval runs per rendered frame
  using the `dt_us` field (default 10000 µs = 10 ms). Display refresh (60 fps) is
  independent of the VM step rate; `dt_us` is an explicit input to each eval.
  Each complete eval leaves all nodes evaluated for display.
- **Step:** Steps one graph node in topological order (see below).
- **Reset:** Stops running, resets VM slots/state via `ccvm_init()`, clears the
  step cursor to the first node, clears display state, and resets the scenario
  row.
- **dt_us:** Directly editable text field, uint32 range 0..4294967295 µs
  (~71.58 minutes), default 10000 µs (10 ms).
- **Inputs:** Taken from each `Input` node's `param0`; a loaded Scenario CSV
  overrides `param0` (and optionally `dt_us`) per eval.
- **Cycle-scoped values:** On Reset, graph load/edit, and at the start of every
  new eval cycle, every computed node is marked unevaluated and its title band
  shows `= ?`. The exceptions are `Input`, `Const`, `ConstI32` and `ConstU32` nodes: their
  values are known from the graph configuration and display immediately.
  A computed node produces a value only when it executes, and its output is
  visible on downstream input ports only after it has executed in the current
  cycle; downstream nodes/ports show `?` until then. Parameter and graph edits
  restart the cycle unevaluated (no eager preview evaluation/trickling).

### Node stepping (VM-driven)

- `Step` evaluates exactly one node in topological order using the C VM.
- Only **computed** nodes are step targets, in VM instruction (`pc`) order
  (from builder debug metadata).
  - `Input`, `Const` and `ConstI32` are **passive known values**: they are not
    stepped; their values are seeded at cycle start, and `Input` values are
    written to the VM input slots before execution. Stepping therefore starts
    at the first computed node they feed into.
  - `Output` nodes are **passive**: they eagerly show their source node's value
    as soon as that source has been evaluated (an Output node has no VM
    instruction to execute).
- The next node to execute is highlighted with a green title band and border,
  and the word `NEXT` right-justified in its title band.
- At the start of a step cycle, all computed-node evaluated state is cleared
  (title bands show `= ?`), while `Input`/`Const`/`ConstI32`/`ConstU32` values remain
  visible because they are known from the graph configuration. Each stepped
  node is marked evaluated and its output becomes visible to downstream inputs
  for display.
- When a computed node is stepped:
  - VM instructions are executed with `ccvm_eval_step()` until the node's
    instruction has executed (including any preceding `Const` instructions);
    its output is read from the VM slot via `ccvm_get_slot_bits()` immediately
    after execution (before any later slot reuse) and stored for display.
  - After each step, passive `Output` nodes whose source is now evaluated update
    eagerly.
- When the last step target executes, the editor finishes the VM eval (reaches
  `CCVM_OP_END`) and the cycle is complete: final values remain visible for
  inspection and `NEXT` wraps to the first computed node of the next cycle.
  Pressing `Step` then starts the new cycle: computed-node values are cleared
  back to `= ?`, `Input`/`Const`/`ConstI32`/`ConstU32` values are seeded, and the first
  computed node executes.
- Selection (gold border) is independent of `NEXT` (green title band/border).
- Compiled programs use builder O0, so every non-input graph node maps 1:1 to a
  VM instruction and no node is removed by DCE/CSE/folding; the step order is
  exactly the VM instruction order.
- `Run` and `Step` share the same VM instance/state. Starting `Run` from a
  partial step cycle resets state and starts from the top of the eval cycle.
- The C VM hooks are used for the step API
  (`ccvm_eval_begin/step/abort`, `ccvm_get_slot_bits/state_bits`); they are
  compiled out completely when `CCVM_ENABLE_HOOKS` is not defined.

## Validation and errors

`validate::validate_graph` runs on every graph change and produces messages for:

- unconnected node inputs
- cycles in the graph
- self-links
- links referencing missing nodes
- input ports with multiple drivers

The Status panel sits directly under the Inspector in the right sidebar (same
width, resizable via the divider). Like the Inspector it has a fixed-row layout
(unused rows show a dim `-`), its height is independent of the number of
errors/issues, and its contents scroll with the mouse wheel or right-hand
scrollbar. Rows are:

- `nodes: N  links: M  selected: K`
- `vm: ok` or `vm: -`, followed by `slots: N  state_words: M` (or
  `vm: -  (not compiled)`)
- `scenario: row X/N` when a scenario is loaded (the row currently being
  evaluated, 1-based; before the first cycle it shows row 1), or `scenario: -`
- `bb: <output path>` for the last successfully compiled `.bb` (or
  `bb: (not compiled)`). There is no embedded button: every `Compile` opens the
  destination picker with the last written path/name pre-filled.
- `error: -` or the current compile/load error
- `issues: N` followed by every validation issue (`! ...`).

Nodes with unconnected inputs get a red border and red input port dots.
Compile errors from the builder (e.g. `cycle or unresolved dependency`) are
shown in the Status panel.

## Files: graph JSON and Scenario CSV

### Graph JSON

`Save` / `Load` use the in-app file picker (default names
`/tmp/ccvm_editor_graph.json` / `/tmp/ccvm_scenario.csv`). Schema:

```json
{
  "nodes": [
    {"id": 1, "kind": "input", "label": "in", "x": 60, "y": 60,
     "p0": 5, "p1": 0, "p2": 0, "flags": 0}
  ],
  "links": [
    {"from_node": 1, "from_out": 0, "to_node": 3, "to_in": 0}
  ]
}
```

- JSON is pretty-printed with 4-space indentation (one key per line, arrays indented, no trailing newline), matching the editor `.json` sidecar emitted next to each compiled `.bb`.
- `kind` names are produced by `iojson::kind_name` / parsed by
  `kind_from_name`; unknown kinds load as `const`.
- `p0`, `p1`, `p2` are `param0`, `param1`, `param2`.
- For `Table1D`, optional fields `tc`, `tx[]`, `ty[]` store the table
  (`tc` clamped to 8).
- Links reference ports by port index (`from_out`, `to_in`), not port id.
- Labels are JSON-escaped on save.
- Loading a graph remaps restored sparse ids onto ports, clears any loaded
  scenario, auto-layouts, and centers the view.

### Compiler-input JSON (also accepted by Load)

The editor accepts the `ccvmtool` compiler input schema as well as its own graph schema. A file like:

```json
{
  "inputs": [{"id": 1, "name": "throttle", "type": "fx"}],
  "nodes": [
    {"id": "c", "op": "CONST", "value": 2.0},
    {"id": "add", "op": "ADD", "a": "throttle", "b": "c"}
  ],
  "outputs": [{"id": 10, "name": "torque_out", "type": "fx", "src": "add"}]
}
```

is detected automatically (`inputs`/`outputs` present, or a `nodes` entry with `op`) and converted into an editor graph:

- `inputs` -> `Input` nodes (numeric ids preserved, `name` becomes the label, `type` maps to `vtype` `fx16`/`fx8`/`fx24`/`i32`/`u32`)
- `nodes` -> editor nodes (`op` mapped to the corresponding typeless node kind; `CONST` becomes `Const` with FX16 value)
- `a` / `b` / `c` references -> links into input ports 0/1/2
- `outputs` -> `Output` nodes (numeric ids preserved, `src` linked to the output input)

The loaded graph is editable, steppable and compilable normally. The editor always compiles at O0 for 1:1 node stepping; an `opt` field in compiler JSON is ignored by the editor. `ccvmtool compile` also accepts both this schema and the canonical editor graph schema. See `AGENTS.md` for the rule that both schemas and all consumers must stay in sync.

### Scenario CSV

`Scenario` opens the picker for a CSV file. Leading comment lines (`# ...`) and
blank lines are skipped. First remaining line is the header; each following line
is one eval row.

```csv
# graph: examples/add.json
# dt_us: 10000
dt_us,driver_torque_nm,boost_assist_nm
10000,100,20
50000,200,5
```

Directives in comment lines:
- `# graph: <path>` — **required**. Loads that graph automatically before
  mapping the header to inputs. Relative paths resolve against the scenario
  file's directory first, then as written (relative to the editor's working
  directory). The loaded graph is auto-layouted/centered, the VM is recompiled,
  and the step cycle is reset. Missing `# graph:` metadata or a missing graph
  file is an error: the message is shown in the picker, which stays open so you
  can choose another scenario or cancel (`Close` / `Esc`).
- `# dt_us: <value>` — default eval time in microseconds (u32) when the CSV has no `dt_us`
  column (a `dt_us` column still overrides per row).

Columns:
- `dt_us` (optional column) overrides `dt_us` for that eval (parsed as u32).
- Other columns map to an `Input` node by integer node id or by node `label`.
- Values parse according to the mapped `Input` type: decimal fixed point for `fx16`/`fx8`/`fx24`, signed integer for `i32`, unsigned integer for `u32`; `true`/`false` also accepted (`1`/`0`).
- Unknown columns are ignored; rows wrap back to the first row.
- Loading a graph (via `Load` / `L` / the picker) unloads any loaded scenario
  completely, as if it had never been loaded; the status line reports
  `loaded graph (scenario unloaded)` in that case (otherwise `loaded graph`).
- In node-stepping mode a scenario row is applied at the start of each cycle.

## File picker

Modes: Open graph (`Load` / `L`), Save graph (`Save` / `S`), Open Scenario
(`Scenario`), Compile to `.bb` (`Compile` / `C`).

- Default directories: Load and Scenario open in the editor's examples
  directory; Save opens in the startup working directory; Compile opens in the
  startup working directory with `out.bb` on the first compile, then in the
  directory/filename of the last successful compile.
- Filters: Load (Open graph) lists only `.json` files; Scenario lists only
  `.csv` files; directories and `..` are always shown. Save and Compile are
  unfiltered.
- `dir:` field is editable directly (Enter or `Go` applies; invalid paths show
  an error).
- `..` is listed first as a normal folder entry to go to the parent directory.
- Folder and file icons are drawn natively.
- Mouse wheel or the right-hand scrollbar scrolls long listings.
- `name:` field is editable; Enter or `Open`/`Save`/`Compile` confirms, `Close`
  or Esc cancels.
- In Open/Scenario mode clicking a file loads it immediately; in Save/Compile mode
  clicking a file fills the name field; the confirm button reads `Save` or
  `Compile` in those modes.

## Example graphs (`examples/`)

`examples/` contains 49 automotive-themed example graphs, one for every node kind in the RMB menu. Each file is named after its focus node kind (`hyst.json`, `table1d.json`, `bit_and.json`, `lpf.json`, ...). `examples/README.md` has the full table of graph -> scenario -> focus node -> automotive use.

The **Load** and **Scenario** pickers default to `examples/` when the editor starts from `tools/editor` (resolving `examples`, `../examples`, or `tools/editor/examples` relative to the startup directory, falling back to the startup directory). Save and Compile pickers still open in the startup working directory. The Scenario picker filters to `.csv` files only (plus directories and `..`). Clicking an example in the Load picker or a scenario in the Scenario picker loads it immediately.

`examples/` also contains 49 matching scenario CSVs (`<name>.csv`, each starting with `# graph: <name>.json`), one per example.

## Known limitations

- `Table2D` is not available: the builder has no `ccvm_build_table2d` API.
  (Table1D is supported.)
- Node labels are not renameable in the UI; node ids are the stable identity.
- No multi-select.
- The TTF is loaded and used for raygui and canvas text, but intentionally not
  unloaded at exit (the raygui/raylib binding path crashed on `UnloadFont`).
- `Run` steps one full eval per rendered frame with the configured `dt_us`; it is
  a display-rate-driven simulator, not a wall-clock scheduler.
- Compile output path is per-session (not persisted between runs); each Compile
  opens the picker prefilled with the last written path/name and overwrites
  without prompting.
- Node values are captured per instruction during stepped/run evals and are
  gated by an evaluated flag per node: unevaluated computed nodes display `= ?`
  in the title band, `out = ?` in the inspector, and `?` on their input ports
  until their upstream source node has executed in the current cycle. `Input`,
  `Const` and `ConstI32` are initially valid because their values are part of
  the graph configuration, and `Output` nodes eagerly mirror their source as
  soon as the source is evaluated.
