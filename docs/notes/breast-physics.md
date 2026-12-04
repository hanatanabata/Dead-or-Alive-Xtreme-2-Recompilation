# Breast physics

How the title simulates breast motion, and how the optional presets
(`doax2_bust_physics`, `src/doax2_bust_physics.cpp`) change it.

## It is blend shapes, not bones

Character skinning matrices never pass through the vertex-constant upload
`826FA7D0`: a capture of every upload of 12 or more registers in the jet ski,
pool hopping and volleyball scenes showed only the same three camera/object
sites as the title screen. The chest is instead deformed with blend shapes
(geometry layout 7, the "deformation recipe" documented in
`60fps-title-boundary-audit.md`, log 070): a base plus targets for +x/-x,
+z/-z and, per side, +y/-y.

## The springs

Per deformation slot (0..3, one per simulated girl) the state is at
`833A10D0 + 384 * slot`: three 112-byte spring blocks and shared fields.

| Block offset | Meaning |
|---|---|
| +16 | position (float4) |
| +32 | previous position (copied from +16 at the start of each step) |
| +48 | velocity |
| +64 / +80 | anchor positions (chest bone and its previous value) |
| +96 / +100 / +104 | "kick" timer state used when the anchor moves sharply |

| State offset | Meaning |
|---|---|
| +348 | parameter set (type) |
| +352 | optional per-state limit override flags (+336 / +340) |
| +372 | step accumulator |

- `8248A640(girl, slot)` adds the title's per-frame tick (`833B84CC`, see
  `native60-timing-experiment.md`) to +372, calls `82489D68` once per whole
  step, blends +32 toward +16 by the remaining fraction into +0, then calls
  `8248A348`. The step is therefore fixed-rate and independent of 30/60 FPS.
- `82489D68(girl, slot)` advances all three blocks. The anchor comes from the
  girl's bone palette at `833B5310 + 2048 * girl` (bone index per block from
  the table at `82C37D8C`). Per block:

  ```
  a   = pos * stiffness[type] + (anchor - previous anchor) * gain[type] + gravity term
  vel = clamp((vel + a) * damping[type])
  pos = clamp(pos + vel)
  ```

- `8248A348` builds the blend recipe from **block 0 y** (one breast's vertical
  spring), **block 1 y** (the other's) and **block 2 x / z** (shared sideways
  and front-back).

Parameter tables (`83C0A700`..`83C0A830`, values as logged at runtime; the
three types are identical except for small differences):

| Table | x | y | z |
|---|---|---|---|
| stiffness `83C0A740` + 16*type | -0.04 | -0.08 | -0.03 |
| velocity kept per step `83C0A770` + 16*type | 0.9 | 0.97 (0.96) | 0.5 |
| anchor gain `83C0A7A0` + 16*type | -7 (-8) | -8 | -3 |
| velocity limits `83C0A720` / `83C0A730` | ±0.2 | ±0.2 | ±0.2 |
| position limits `83C0A7D0` / `83C0A7E0` | ±1 | ±1 | ±1 |

## Why it looks wrong, and the presets

The two vertical springs are solved separately with nothing coupling them,
and keep 97% of their velocity per step (damping ratio about 0.05), so the
sides bounce out of sync and ring for seconds after the body stops.

The hook on `82489D68` runs after each original step and, in place:

- removes a share (`coupling`) of the left/right difference of blocks 0 and 1,
  in position and velocity;
- multiplies every block's velocity by `damping`;
- multiplies every block's position by `amplitude` (custom mode only; the
  presets keep 1).

Each is a blend toward a state the original clamps already allow. The factors
compound once per step (about 30 per second), so they must stay close to 1:
a first attempt with damping 0.85 and amplitude 0.9 removed almost all motion.

| Preset | coupling | damping | vertical velocity kept |
|---|---|---|---|
| Soft | 0.15 | 0.96 | ~0.93 |
| Medium | 0.30 | 0.93 | ~0.90 |
| Firm | 0.50 | 0.89 | ~0.86 |

Medium was preferred in testing. Mode 9 (Frozen) zeroes all springs and was
used to confirm the identification: the chest becomes rigid.

## Not the breast physics

`825B7C08` / `825B87B8` / `825B8AD8` are an angular spring hierarchy, but they
run only from the stage update `825E6A30` on four global hierarchies at
`83C67F60` (scene props). `82513930`'s per-record calls (`825141F0` etc.) are
four-limb IK with a ground clamp.
