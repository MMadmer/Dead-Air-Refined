# Movement of characters: what the present clips allow

A study of 27.12.2026: whether the characters can move much better with the clips the game has, whether full motion
matching is possible, and in which order the work would go. All ten steps were built on it at once: how the game does it
now is told in [`ENGINE_ARCHITECTURE.md`](ENGINE_ARCHITECTURE.md), [`ANIMATIONS.md`](ANIMATIONS.md) and
[`NPC_AI.md`](NPC_AI.md), and where they differ from this study, they hold. The technology it rests on is that of
Unreal Engine 5.9 (motion matching, warping, foot placement, dead blending, physical animation), read in its sources and
described anew; no code of it is taken.

## The answer

- **Yes, a much better look is possible with the present clips.** Most of what is seen as poor is not a lack of clips:
  nothing fits a clip to the speed of the body, so that the feet slide wherever the two differ; every start and stop is a
  jump of speed; a character turns or runs aside in four directions only. All three are cured by arithmetic on the clips
  there are.
- **Full motion matching is possible for a part of the movement, and the material is thin.** The search itself is cheap and
  simple. What it needs is clips in which a body really starts, stops and turns. The everyday clips are loops in place and
  hold none of that; the scenes of the game do: about 75 s of different walks with a weapon in the hands (264 s with
  everybody who walks the same way) and about 60 s of runs from cover to cover. That is enough to try the calm walk and the
  crouched run. It does not cover fighting: there are no starts, stops or pivots aimed at an enemy, aside or backwards.
- **In a fight** the same search still picks the loop and the step at which it is entered, and warping, a planted foot and
  smooth speeds do the rest. A pivot or a push-off no algorithm can invent; it comes only with new clips, and the design
  below takes them without a change when a mod or an update brings them.
- **The processor is no limit.** Poses are made on many threads already. By the count of its operations a search among the
  thousand poses of the loops takes a few microseconds, among the twelve thousand of the travelling clips 20 to 40. A
  character searches ten times a second and at once when what is asked of it changes, so 50 of them take well under a
  millisecond of one core a frame.

## What was measured

The motion sets of the game's archive were read by a script: the pose of every key on the skeleton of a stalker, and from
the feet, while they are down, how fast the ground goes under them. That is the speed at which the clip would not slide.
Both feet are averaged. For the walks they agree within a few per cent; for the run forward one foot says 3.9 and the other
3.4 m/s, so that number is good to about 7 % either way.

### People: the clip's own speed against the speed the body is moved with

| Movement | Clip | The clip, m/s | The body, m/s | The body against the clip |
|---|---|---|---|---|
| calm walk | `norm_walk_fwd_1` | 1.14 | 1.1 | 0.96 |
| calm run | `norm_run_fwd_1` | 2.92 | 3.0 | 1.03 |
| danger, walk forward | `norm_walk_fwd_0` | 1.77 | 2.5 | **1.41** |
| danger, walk back | `norm_walk_back_0` | 1.80 | 1.7 | 0.94 |
| danger, walk aside | `norm_walk_ls_0`, `rs_0` | 1.98, 2.00 | 2.0 | 1.00 |
| danger, run forward | `norm_run_fwd_0` | 3.66 | 4.5 | **1.23** |
| danger, run back | `norm_run_back_0` | 3.01 | 2.0 | **0.66** |
| danger, run aside | `norm_run_ls_0`, `rs_0` | 2.05, 2.03 | 2.0 | 0.98 |
| crouched, walk forward | `cr_walk_fwd_0` | 1.05 | 1.3 | **1.24** |
| crouched, walk back, aside | `cr_walk_back_0`, `ls_0`, `rs_0` | 1.05, 1.09, 1.08 | 1.0, 1.2, 1.2 | 0.95, 1.10, 1.11 |
| crouched, run forward | `cr_run_fwd_0` | 2.46 | 2.5 | 1.02 |
| crouched, run back, aside | `cr_run_back_0`, `ls_0`, `rs_0` | 2.50, 2.46, 2.48 | 1.7, 2.0, 2.0 | **0.68**, 0.81, 0.81 |
| panic | `norm_escape_0` | not known: 6.5 by one foot, 4.2 by the other | 9.0 | 1.4 to 2.1 |

A calm stalker walks almost without sliding, a fighting one slides forward by 0.7 to 0.8 m in every second and steps on the
spot when he backs away at a run. This is the difference everybody sees and it needs no new clip.

### People: do the loops fit each other

| What | Found |
|---|---|
| Travel of the root | none in any of the loops: all are in place |
| The step of the fighting loops | The same foot comes down at the same share of the loop: within 15 degrees of the middle of the group for the four runs and the crouched runs, 20 for the four walks, 30 for the crouched walks. All standing ones are 27 keys long |
| Diagonal runs | Four exist (`norm_run_fwd_ls_0`, `fwd_rs_0`, `back_ls_0`, `back_rs_0`), three of them in step with the others; the game asks for none |
| Out of step with the fighting ones | the calm walk and the calm run |
| Step marks | On 18 of the 56 walks and runs of the common set, on all that are asked for in a fight; on none of the other sets (the zombies, the exoskeleton, the barman, the scenes) |
| Fades | 0.5 s for almost every loop of the legs |
| The last key | In the files one step before the first. The game closes the seam at load: the last key becomes the first one, and a loop runs over the number of the keys less one. Whatever measures a clip reads it after that and wraps over the same number |

The loops of one gait can therefore be blended with each other as they are, which gives any direction instead of four.

### People: clips in which the body really moves

| Set | Travelling clips which fit | What is in them |
|---|---|---|
| `stalker_scenario_animation` | 264 s in all; about 75 s and 85 m of different ways, with 7 to 20 starts | The soldiers' walk through the tunnel at 0.7 to 1.2 m/s with a weapon ready, turns of 20 to 90 degrees, halts, a crouch out of a walk, a run of 2.3 m/s |
| `stalker_scripts_animation` | about 60 s of runs, a third of it one steady straight run of 2.5 m/s; some 20 s of walking | From the knee into a crouched run and down to the knee again (`stn_run`, `stn_coverture_1` to `6`), a walk with turns. Two climbs of a spiral stair and the jumps are of no use here |
| `stalker_animation`, `stalker_smart_cover_animation` | about 30 s | A soldier's walk, entries into cover |

The tunnel is walked by up to eight people on one and the same way: that adds gaits, not turns, starts or stops. In the
walks a foot stands still on the ground for more than nine tenths of the way, so their travel can be trusted. In the runs it
does for 33 to 63 %, as a run has flight in it; their travel is still to be proved.

### Beasts

The rate of a beast's clip follows its speed only for the pairs of a walk and a run which its set lists as speeding up; all
other gaits play at the author's rate. Where it follows, it does so from the speed the configuration calls the clip's own,
and that is often not the one its feet show:

| Beast | The clip's walk, m/s | The configuration | The clip's run, m/s | The configuration |
|---|---|---|---|---|
| dog | 1.47 | 1.45 | 6.99 | 7.4 |
| boar | 1.53 | 1.75 | 4.90 | **7.0 to 8.0** |
| flesh | 1.40 | 1.5 | not found by this method | 8.0 |
| bloodsucker | 1.63 | **2.15** | 6.22 | **7.8 to 8.4** |

A running boar slides by a third of its way, a bloodsucker by a quarter. The beasts have a trouble of their own besides:
many gaits are marked as clips which stop at their end, so that a run begins anew with a fade at every stride, the rate
jumps below half the speed, and a turn over 30 degrees stops the beast on the spot.

## What the game does already

| Part | State |
|---|---|
| Poses on many threads | Yes: one job a skeleton makes the pose, the mixing, the feet on the ground and the matrices. The clocks of the motions, their ends and the choice of a clip stay on the game's thread, because scripts and the AI answer them; so do the hands in the first person |
| Transitions | A new cycle comes in over the pose that was shown, which goes on by its own velocity and comes to rest. It is the idea Unreal calls dead blending, and in two respects the game's is better: the velocity is exact, and an interrupted fade is shortened at once |
| Feet | A foot is locked to the ground by toe, heel and side, its landing is foreseen, the pelvis follows. Only for clips with step marks, or for models which tell `step_height` |
| The way ahead | The rest of the path with its speeds is known, where Unreal has to guess it from a stick. Three limits: a new path may replace it at any moment, a door or another body stops a character within one frame, and in danger the corners of the path are sharp |
| The nearest pose | Found already for the hands of the first person when a cycle begins (`match_cycle_start`) |

## What carries over from Unreal

| Part | Verdict | For the game |
|---|---|---|
| Speed of a clip from its feet | take, made sturdier | Once at load, for every set, a mod's too: speed, direction, turning, the contacts of toe and heel, the phase of the step, and how far the result can be trusted. Everything below rests on it |
| Stride and orientation warping | take, simplified | The step is made longer or shorter, 0.6 to 1.35 times: beyond that the pelvis has to drop by a tenth of a metre; the legs are turned towards the way by at most 45 degrees while the chest stays on the target. The rest is a change of the rate by 0.85 to 1.2, of the torso together with the legs, or arms and legs part |
| Entering a loop at the matching step | take first | The next loop begins at the pose whose feet are nearest: twelve numbers a pose, works for beasts and the player's legs. The search the hands have is moved to where all can use it |
| The search with a trajectory | take | 28 numbers a pose, the way from the path in place of a prediction, its corners rounded for the search alone, small advantages for the pose that plays, no return to a pose within 0.3 s. Exact comparison of all poses: trees and compressed indices pay from some tens of thousands |
| Dead blending with a rest time for each joint | take | A joint coasts as long as its way to the new clip asks. The present fixed 0.07 s with fades of 0.5 s leaves the old pose hanging half visible |
| Foot placement | in part | The game's lock and landing are better. To be taken: the ground asked under the held foot, when a foot may stand again, the lifted heel, the pelvis' formula and springs, a step of the body kept out of the picture |
| Offset of the root, steering, slope warping | leave | The picture would trail the body by 0.4 to 0.7 m, and bullets and sight read the same pose |
| Physical animation | take for dying | The library of the physics has the motor, the game's joints know a drive to a speed only: one to an angle is to be added. Gravity here is twice the real one, so the springs are 1.4 times quicker than Unreal's for the same sag. A dying body keeps its velocities and its muscles for about a second, legs giving way first; today it falls limp at once |
| Hits on the living | simplified | Damped springs on some eight bones added to the present clips, by the force and the place of the hit, the weapon with them; no simulation |
| Straps, tails, ears | simplified | One spring a bone, in the space of its parent |
| Motion warping | take for the body only | A clip which ends at a seat, a bed, an entry into cover, a paired attack is bent so that the body ends there. Hands that reach for what they touch are ruled out |
| Budget of animation | as a safety valve | Sleeps while 50 characters fit into 1.5 ms; then the least visible are posed more seldom, never frozen |
| Automatic motion of the root, choosers, sample content | leave | They stand for things this game has in another form or must not use |

## The order of the work

Each step stands alone, is seen alone and changes no file of a mod, no length of a clip and nothing in a save.

| | Step | What it gives | Needs |
|---|---|---|---|
| 1 | What a clip's feet say, at load | Step marks for the sets which have none: the feet of zombies and the exoskeleton stand on the ground at once | - |
| 2 | Step sounds by the clip's own time | A step sounds when the clip passes the moment `step_params` names. Today the moments are counted from the start of the clip by the clock: after thirteen turns of a run they are half a step off, and any change of the rate or of the entry would part them from the feet at once. NPCs hear these steps | - |
| 3 | Rate, stride and direction by the real movement, of NPCs and of the player's own legs | The end of sliding feet; any direction instead of four | 1, 2 |
| 4 | Entering loops at the matching step; rest time by joint | No scissoring legs, no hanging pose | 1, 2 |
| 5 | Speeds which rise and fall, a stop planned on a step | Starts and halts with weight | 1, 3 |
| 6 | Feet: heel, pelvis, ground under the held foot, a landing foreseen along the path; turning on the spot led by the feet | Stairs, slopes, a turn that steps instead of gliding | 1 |
| 7 | Beasts: gaits which go on, a rate for all of them, turns without a halt, a lean, four feet on the ground | The dog and the boar run instead of twitching | 1 to 4 |
| 8 | The search with a trajectory: the calm walk and the crouched run on the scenes' clips | Full motion matching where there is material | 1 to 6 |
| 9 | Dying with muscles, hits by force, gear and tails, seats and entries into cover on the mark | A body that reacts | - |
| 10 | The hands of the first person: their own transitions, one layer of springs for sway, landing and recoil | The first person | - |

There is a set for the wounded besides, `dmg_norm_`, ten walks and runs with turns: the game loads it by name and never asks
for it. It costs a condition in the choice of the clip and can go with step 3.

Steps 1 to 5 give most of the difference for people. Step 8 is worth trying on the calm walk first: if it does not look
better than steps 1 to 6 there, more clips would not help the rest either.

**Step 1 in detail.** The result belongs to a clip and a skeleton together, while a set and its marks are shared by all
models which name it: it is kept beside the motion, one for each skeleton, and never written into the marks of the set.

- The period is the number of the keys less one; every difference wraps over it. A clip which stops at its end is measured
  as one that does not repeat, and so is a cycle whose end does not run into its start.
- The points are the tip of the toe, the heel and the side of the sole, as the feet on the ground use them, not the joint of
  the toe. The lowest of them within a tenth of its heights tells the floor.
- The speed is the one most of the low samples agree on, then a weighted fit of a straight movement with a turn. A turn
  counts from 3 degrees a loop.
- A contact begins under 4 cm of height and a residual of 0.25 of the speed and 0.15 m/s, ends over 6 cm or 0.45 and
  0.24 m/s; gaps of one key are closed, contacts of one key dropped.
- Trust: the residual up to 0.10 of the speed is good, to 0.25 usable. Above it, with the feet apart by more than a quarter,
  or with a foot down for less than 15 % of a moving loop, the answer is "not known" and the clip plays as it does today.
  The clip of panic is such a one.
- A contact over the seam is stored as two intervals. A landing at the very beginning is moved to a millisecond, or the
  search for the next landing never finds it. A clip with the flag of an idle foresees no landing.
- Who wins: marks of the author, then `step_height` of the model, then what was derived.
- To be tested on made-up legs: a known speed, a known turn, a limp, feet which slide, a contact over the seam, a clip of
  two steps.

**Threads.** The search is a pass of its own in the phase of the poses, before they are made: the game's thread writes what
each character wants, the jobs search, the game's thread starts what was found, all in the same frame. The trajectory and
the movement use one function, or a character would be told one way and go another. When the path is replaced or the body is
stopped, the search is asked at once, and the loop goes on until a better pose is found.

**Risks.** The bullets and the sight of an NPC read the pose, so what turns the chest or the head must stay within what
the aim corrects. Slower starts change how long a character is exposed when he leaves cover: the ramp has to be short,
about a quarter of a second, and off for scenes and smart covers. Scripts which wait for the end of a motion must get it
at the same time as now. The length of a clip and its keys stay as they are; what step 3 changes is how fast a loop of
the legs is played, as it is changed for some gaits of the beasts today, with its marks and its sounds. Whether that is
allowed is a decision to be made before step 3. Without it the stride alone carries the difference: about 4 % of the danger
walk would still slide and a fifth or more of the panic. Clips of mods which cannot be trusted by step 1 play as they do
today.

## What only new clips would bring

Starts, stops and turns of 90 and 180 degrees with a weapon at the shoulder, in the directions of a fight, standing and
crouched: some 60 to 100 short clips, three to five minutes. Sets under free licences which were found (100STYLE, the CMU
library, Quaternius) hold walks and runs without a weapon; the legs of such clips could be used under the game's own
upper body. Whether to take them is a decision of its own.

## What was not proved

All costs are counts of operations, none was run. The look of the steps above was not seen: the thresholds are starting
values. Four beasts and the common set of the people were measured; the player's own legs and the other beasts were
read, not measured. The scenes' clips were judged by drawn skeletons, not in the game.
