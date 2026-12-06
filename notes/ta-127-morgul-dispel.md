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
