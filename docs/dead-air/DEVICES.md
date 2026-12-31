# Devices

Everything a person holds, wears or presses is the business of one module, `src/xrDevices`: the keyboard, the mouse, gamepads and
the outputs of sound (speakers, headphones, a headset). It has threads of its own, so a device is read when it speaks and not when a
frame comes round, and a device that is slow to answer - a gamepad over the air, an output that has to be looked for - never holds
the frame, the mixer or the start of the game.

## Threads

| Thread | Does | Never |
|---|---|---|
| Gamepads | opens and closes the gamepads as they come and go, and reads the open ones a thousand times a second, asleep in between. Ten times a second while there is none, or while no window of the game has the focus | waits for the game |
| Gamepad output | rumble, the motors of the triggers and their resistance, the light, the light of the player's number: of every kind the latest wish is kept, an older one that was not sent is dropped. Sends what is new and nothing twice; a gamepad that is played with no more, and the last one at the end, is left at rest | is waited for, but at the end |
| Sound outputs | lists the outputs and hears of one that came or went and of the system's choice, by the system's own notice | is the mixer, or opens an output |
| Key times | Windows only: hears the keyboard by raw input, and notes when each key went down and up | says what is pressed |

The keyboard, the mouse, the text and the focus are heard on the thread of the window, as both systems require, and go into the
queue from inside the message, not from the library's list of events. The window library listens to the mouse on a thread of its own
and stamps every step of it. What key is pressed is told by the window's messages alone: they come after the layout, the input
method, the overlays and the programs that give keys another meaning, and after them stand Alt+Tab and Alt+F4 as well. Their clock on
Windows goes in steps of fifteen milliseconds, and that alone is mended by raw input (`KeyTimes.h`).

## The queue

`EventQueue.h`: one ring of 4096 without locks, from any thread to the game: `{ time, device, kind, down, code, x, y }`. The time is
that of the device in nanoseconds, and the game reads all of them in its order, whatever device they came from.

- An act - a key, a button, a trigger pulled or let go of, a character, a finger, a gamepad that comes or goes, the focus - is never
  lost. A press and a release between two frames are heard as both. Three quarters of the ring are kept for acts, and one that
  finds even those full waits beside it.
- Of motions 1024 wait one by one, and what comes beyond them is added up; of a stick and a trigger the last place counts.

## Two readings a frame

At the beginning of the frame `CInput::OnFrame` hears everything that has come. Right before the view is made `CInput::LastLook`
takes the newest motion of the mouse, of the sticks, of the gyroscope and of the touchpad, up to the first act: a press is heard in
the next frame, with the view it was made at.

A stick and a gyroscope are speeds, so what they come to is their speed over the time it lasted, by the stamps of their events and not
by frames (`Motion.h`): `IInputReceiver::IR_OnControllerStick` is told where the stick stood on average since the last time and for
how many seconds. The view turns alike at thirty frames a second and at three hundred. Frames made for a film go by their own
clock.

Without the focus everything held is let go of at once. A button that is still held then acts when it is pressed again, a stick when it
is moved again.

## The outputs of sound

`OutputChoice` in `SoundOutputs.h` says which one is played on: the player's own while the computer has it, else the system's,
whichever that is at the moment. The mixer's thread is told of a change and opens the output; it never looks for one, and the frame
waits for neither. While the library opens another output nothing is heard, as nothing can be. Headphones are told from
speakers by the library once the output is open, for only an open one says it.

## What stays

`CInput` is what the game talks to: receivers, bindings, names of keys, codes (`EMouseButton`, `EControllerButton`, `EControllerAxis`),
the cursor and the text. Its face, the bindings of players and everything scripts call are as they were. `SoundDevice` is the
output itself; which one it is, is asked here.

## Both systems

The module speaks to SDL and to OpenAL Soft, and to the system itself in one place, `Platform/KeyListener.h`: the listener of
Windows, and none on Linux, where the window system says the time of a key to the millisecond (`ENGINE_ARCHITECTURE.md`,
"Portability").

## Control

`devices` in the console lists what is attached and marks what is played with, with the rate a gamepad is read at and how old the events
of the last seconds were when the game heard them, on average and at most. The report of a failure carries the same list without the
names, which may hold their owner's, and without serial numbers; nor does the log name a device by itself.

`src/tests/devices_tests.cpp` holds the queue, the wishes, the motions, the times of keys and the choice of the output,
`src/tests/input_tests.cpp` what the game is told.
