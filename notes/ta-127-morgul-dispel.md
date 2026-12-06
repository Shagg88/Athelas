# The Third Age #127: Morgul Dispel, a figure drawn as black spikes (5 Dec 2026)

Player missingneh, 1.9.11, fps 240, widescreen, 4x AA + SMAA. Two snapshots (C:\Athelas\jobs\out\issue-files\
i127-dispel, i127-dispel2), one with second_core off, one on: the same result.

## Measured
- The 20 pictures before are normal (the spell's white flash included); the spikes are in the snapshot's own frame.
- Every figure in the battle is one model drawn as 428 small draws (fixed function, vs B0060941, one wvp per figure:
  the pieces' vertices are already in the figure's space). The piece counts are identical for every figure and in
  both snapshots.
- Both times it is the second 428-draw figure (draws 435-862) that is wrong, near the camera, lower right; the
  spikes appear between draw 640 and 704. The same shape both times: not a race between threads.
- The player: Morgul Dispel twice in a row once broke the level's scenery ("like when the level is culled behind
  the screen").

## Leads
- fps 240 (the console ran 30): the spell's cinematic hands the camera and the figures' poses back to the battle.
- Snapshot detail added (gpu::VertexSummary): each draw line ends with v0's guest address, stride, format and the
  box its positions span, and how many are NaN or beyond 1e7. A wrecked figure shows as boxes far bigger than the
  other figures' or bad > 0; a camera problem as normal boxes with an odd wvp.
- Not attached: the memory dump (113 MB, too big for the report zip).

## The shared vertex pool (static research, 5 Dec, later)
- The battle figures are drawn by the render command 0xD1980 (table 0x2728DC): three streams from the pool object
  [0x27EB68] = 0x30A928 (0xD17B0), then one DrawIndexedVertices per strip (0xD19A2 loop). The 428 draws are one
  model's strips over one vertex range, not separate parts.
- 0x1F210 makes a posed model's record: a range from each of the pool's two lists (0xE7C50, results stored at
  0x1F312 and 0x1F31E without a check). 0xE7C50 returns -1 when no free range is big enough.
- 0xC1660 copies the posed vertices into frame slot [rec+0x14] (it flips each frame) at (range + cursor) * 12 bytes:
  with -1 it writes from just before the streams and the model's draws read another model's vertices: spikes.
- Hypothesis: the pool runs out when a spell's effects add their own posed models, more so in widescreen (more of the
  field kept). ta_vertexpool.cpp logs each failure with the pool's state. Next: where the pool is made and sized
  (0x30A928 is filled at run time; its maker not found yet) to give it more room.

## The pool's maker found: 0xD9490 (later, 5 Dec)
- Index buffer 0x4CCC bytes = 9830 indices (+0x18 header; general heap 0xD9502 or scene heap 0xD94E1).
- Streams from 0xD8410 (contiguous memory, falls back to the kernel): slots 0/1 of positions 0x12000, then 0x6000,
  then 0xC000 bytes = 6144 vertices each.
- Range lists 0x177820(100 ranges, 0x1800 vertices) and (100, 0x2666 indices). No other code uses those sizes.
- Fix (ta_vertexpool.cpp): all of it 3x when the index buffer comes from the general heap; the failures still logged.
  Unverified in play: if the log shows no "pool is full" lines before the spikes, the hypothesis is wrong.

## Mumak / Shatter Armor (1.9.12 snapshot, 5 Dec 21:30)
- Same pattern (a figure's spikes in the snapshot frame), and after it the battle's haze and lighting stay gone.
  The -1 range also writes indices 2 bytes before the index data (into its 0x18-byte header) and vertices 12, 4 and
  8 bytes before the three streams: lasting damage outside the pool, which fits the lost lighting.
- 0xE7B60 (free) ignores a start it doesn't find in use. So a failed request now gets "the spill": one more pool's
  worth of buffer after the 3x the lists cover (buffers 4x, lists 3x). Overflowing models may share it and draw
  wrong for a frame, but nothing outside the buffers is written.

## 1.9.13/1.9.14 made things worse (6 Dec morning)
- #135 (1.9.14, Helm's Deep: every figure as spikes), #120 again on 1.9.14, #127: spikes "consistently" after a few
  casts. None of the 1.9.14 logs has a "pool is full" line: the pool never ran out. The pool theory is unproven and
  the resize did nothing useful.
- The logs show "thread 0 (priority 100) waited 10 ms for thread 14 and went on beside it" over and over: the gate
  (1.9.13) made host threads that run game code wait for the game thread, which holds it through host waits such as
  D3D_BlockOnTime (it waits for the render thread).
- 1.9.15: gate off by default (XBE_GATE=1), pool back to the console's size (the logging and spill code stay, the spill
  only acts with the resize, so not at all). Back to 1.9.12's behaviour plus the #119 backing and the logging.

## 1.9.14 snapshots with vertex boxes (6 Dec)
- i127-1914a/b: every figure's strips have small boxes (2.0-3.8 units, bad 0): the posed vertices are fine.
- Steps again: the spikes appear between draws 640 and 704 of the scene target, inside the second figure's 428 strips,
  and they are figure-sized: the strips connect the wrong vertices. So the INDICES are wrong, not the positions.
- The indices live in the pool's single index buffer ([pool+8], not double-buffered like the vertex slots); 0x1F3E0
  writes them with the model's vertex range start added (u16). Indices pointing into another model's range would draw
  that model's posed vertices with this model's topology: small box, spiky shape. To check next: when 0x1F3E0 runs
  (once per record or every frame), and whether a record's vertex range can change while its indices keep the old
  start; and whether the render thread reads indices later than the console (the XDK copies indices into the push
  buffer at the draw call).
- Also in the spike frames only: two scenery draws (vs B0160991, t0 82632B00 and 8263AB00) with an all-zero wvp.
