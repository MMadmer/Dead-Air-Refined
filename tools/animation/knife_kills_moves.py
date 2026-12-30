"""What happens in every kill with a knife: which measured motion it is, when the blade is in him, where the one with the knife stands.

The poses themselves are measured (data/knife_kills_poses.json); the places the blade goes into are measured with them.
The moments are those of the measured motion, seconds."""


class Move:
    """`blows`: (how, from, to): the blade stands in the body - in the neck, for NECK - from the one moment to the other, a cut is
    drawn along it. The motion is played until `ends`; he is let go of at `lets_go`. `stands`: how far the eye is from where the
    reference begins the motion, aside, up and ahead before the look, by its own measure: found on its own two bodies, where the
    blade is in the man and nothing else is. `reverse`: the blade is under the little finger. `around`: the measured hand goes
    through the man, who is broader than the one of the reference, and has to be led round him. `keeps`: how much the hands keep to
    where they were measured against what is in their way. `holds`: seconds the blade is held by the place it went into, then it
    goes on in him as the measured one does."""

    def __init__(self, name, what, measured, side, state, blows, stands, lets_go, ends, reverse=False, look=(20, 16), around=False, keeps=0.3,
                 holds=0.20):
        self.name, self.what, self.measured, self.side, self.state = f"knife_{name}", what, measured, side, state
        self.blows, self.stands, self.lets_go, self.ends = blows, stands, lets_go, ends
        self.reverse, self.look, self.around, self.keeps, self.holds = reverse, look, around, keeps, holds
        self.low = state == "low"


THRUST, NECK, CUT = "thrust", "neck", "cut"

MOVES = [
    # He suspects nothing.
    Move("behind_throat", "The hand over his mouth, the arm round his neck and the blade into the throat; he is led down.", "free_bwd_0", "behind", "calm",
         [(NECK, 0.86, 1.22)], (0.00, -0.04, 0.68), 2.25, 2.75),
    Move("behind_collar", "Held from behind with both arms, the blade into the chest from the front, until he goes down.", "free_bwd_1", "behind", "calm",
         [(THRUST, 0.70, 2.10)], (0.00, 0.00, 0.54), 2.50, 3.00),
    Move("behind_neck", "The hand on his face, the blade from the side into the root of the neck, and he is held while he sinks.", "free_bwd_2", "behind", "calm",
         [(NECK, 0.47, 0.95)], (0.00, 0.08, 0.70), 2.45, 2.95),
    Move("behind_turned", "Turned about by the shoulder, the blade under the collarbone.", "free_bwd_3", "behind", "calm",
         [(THRUST, 0.83, 1.28)], (0.00, -0.04, 0.33), 2.15, 2.65),
    Move("front_bent", "Bent down by the head, twice between the shoulders from above.", "free_fwd_0", "front", "calm",
         [(THRUST, 1.27, 1.42), (THRUST, 2.02, 2.18)], (0.00, -0.08, 0.08), 2.40, 2.90, reverse=True),
    Move("front_slash", "One slash across the chest up to the throat.", "free_fwd_1", "front", "calm",
         [(CUT, 0.17, 0.27)], (0.00, -0.04, 0.35), 1.60, 1.90),
    Move("front_chin", "Pushed by the chest, the blade up under the chin.", "free_fwd_2", "front", "calm",
         [(NECK, 0.47, 0.76)], (0.00, 0.00, 0.20), 1.20, 1.60),
    Move("front_backhand", "A backhand into the throat.", "free_fwd_3", "front", "calm",
         [(NECK, 0.55, 1.01)], (0.00, -0.08, 0.40), 1.40, 1.68, reverse=True),
    Move("right_down", "By the back, and down behind the collarbone.", "free_lft_0", "right", "calm",
         [(THRUST, 0.82, 1.66)], (0.00, 0.15, 0.39), 2.05, 2.50, reverse=True),
    Move("right_collar", "Both hands drive the blade down into the throat.", "free_lft_1", "right", "calm",
         [(NECK, 0.88, 1.28)], (-0.05, 0.04, 0.46), 1.75, 2.20, reverse=True),
    Move("right_spun", "Spun by the shoulder, a slash across the back.", "free_lft_2", "right", "calm",
         [(CUT, 0.40, 0.48)], (0.05, 0.08, 0.45), 1.65, 2.10),
    Move("right_chest", "Pulled round by the arm, the blade over the collarbone.", "free_lft_3", "right", "calm",
         [(THRUST, 0.75, 0.93)], (0.00, -0.04, 0.17), 1.45, 1.85),
    Move("left_nape", "By the shoulder, down behind the collarbone.", "free_rgt_0", "left", "calm",
         [(THRUST, 1.03, 1.30)], (0.00, 0.08, 0.18), 2.10, 2.60, reverse=True),
    Move("left_kidney", "Into the chest, and once more into the neck from above.", "free_rgt_1", "left", "calm",
         [(THRUST, 0.97, 1.08), (THRUST, 1.55, 1.70)], (0.00, 0.00, 0.22), 2.35, 2.80),
    Move("left_back", "Into the throat past the shoulder, and held there.", "free_rgt_2", "left", "calm",
         [(NECK, 0.54, 1.30)], (-0.05, 0.08, 0.33), 2.10, 2.60, holds=0.76),
    Move("left_neck", "Into the side of the neck, and pushed off the blade.", "free_rgt_3", "left", "calm",
         [(NECK, 0.74, 1.11)], (0.00, 0.00, 0.20), 2.00, 2.50),
    # He stands ready to fight.
    Move("behind_faced", "Turned to the face by the shoulder, the blade into the side of the neck.", "dng_bwd_0", "behind", "alert",
         [(NECK, 1.00, 1.32)], (0.00, -0.02, 0.38), 1.45, 1.50),
    Move("behind_held", "Held from behind with both arms, the blade round into the root of the neck.", "dng_bwd_1", "behind", "alert",
         [(NECK, 0.62, 1.10)], (0.00, -0.10, 0.77), 1.40, 1.70),
    Move("behind_side", "By the head, into the side of the neck.", "dng_bwd_2", "behind", "alert",
         [(NECK, 0.58, 1.00)], (-0.05, -0.06, 0.67), 1.40, 1.70),
    Move("behind_down", "From above into the nape.", "dng_bwd_3", "behind", "alert",
         [(NECK, 0.58, 0.98)], (0.00, -0.06, 0.50), 1.40, 1.70, reverse=True),
    Move("front_neck", "The gun is pushed away, the blade goes in under the jaw.", "dng_fwd_0", "front", "alert",
         [(NECK, 0.80, 1.15)], (0.00, -0.14, 0.10), 1.35, 1.60),
    Move("front_over", "Over the gun into the neck, the palm in his face.", "dng_fwd_1", "front", "alert",
         [(NECK, 0.79, 1.08)], (0.00, -0.14, 0.12), 1.35, 1.57),
    Move("front_quick", "Past the gun, down behind the collarbone at once.", "dng_fwd_2", "front", "alert",
         [(THRUST, 0.56, 1.03)], (0.05, -0.02, 0.15), 1.35, 1.60, reverse=True),
    Move("front_down", "From above into the throat.", "dng_fwd_3", "front", "alert",
         [(NECK, 0.83, 1.18)], (0.00, -0.10, 0.10), 1.35, 1.60, reverse=True),
    Move("right_backhand", "A backhand under the jaw.", "dng_lft_0", "right", "alert",
         [(NECK, 0.82, 0.96)], (0.00, -0.11, 0.35), 1.30, 1.53, reverse=True, keeps=1.5),
    Move("right_under", "Pushed by the shoulder, the blade under the shoulder blade.", "dng_lft_1", "right", "alert",
         [(THRUST, 0.88, 1.06)], (0.00, -0.18, 0.08), 1.35, 1.67),
    Move("right_above", "From above into the back.", "dng_lft_2", "right", "alert",
         [(THRUST, 0.35, 0.62)], (0.05, -0.14, 0.42), 1.35, 1.67, reverse=True, around=True),
    Move("right_hooked", "By the arm, down into the nape.", "dng_lft_3", "right", "alert",
         [(NECK, 0.83, 1.02)], (-0.05, -0.24, 0.20), 1.30, 1.65, reverse=True),
    Move("left_held", "Held by the back, into the nape.", "dng_rgt_0", "left", "alert",
         [(NECK, 0.94, 1.18)], (0.00, -0.10, 0.18), 1.40, 1.65),
    Move("left_pressed", "Pressed to the blade, into the neck from the far side.", "dng_rgt_1", "left", "alert",
         [(NECK, 0.57, 0.92)], (0.05, -0.14, 0.72), 1.40, 1.67),
    Move("left_turned", "Turned away, into the nape.", "dng_rgt_2", "left", "alert",
         [(NECK, 0.83, 0.93)], (0.00, -0.02, 0.34), 1.40, 1.65),
    Move("left_side", "By the head, into the nape from the side.", "dng_rgt_3", "left", "alert",
         [(NECK, 0.62, 0.80)], (-0.05, 0.02, 0.66), 1.35, 1.60, reverse=True),
    # He sits or squats.
    Move("low_behind_collar", "The head held back, the blade down into the chest.", "sit_bwd_0", "behind", "low",
         [(THRUST, 0.99, 1.50)], (0.00, 0.00, 0.26), 2.10, 2.60, reverse=True),
    Move("low_behind_throat", "The arm round his neck and the blade into the throat, and the head is held.", "sit_bwd_1", "behind", "low",
         [(NECK, 0.52, 0.73)], (0.00, 0.00, 0.45), 1.70, 2.15),
    Move("low_front_pressed", "Pushed back, both hands press the blade into the neck.", "sit_fwd_0", "front", "low",
         [(NECK, 1.58, 2.40)], (0.00, -0.04, 0.49), 2.45, 2.85, reverse=True, around=True),
    Move("low_front_chin", "The palm in the face, the blade under the chin.", "sit_fwd_1", "front", "low",
         [(NECK, 0.68, 1.30)], (-0.05, -0.01, 0.60), 1.85, 2.30, holds=0.62),
    Move("low_right_throat", "Into the throat.", "sit_lft_0", "right", "low",
         [(NECK, 0.53, 1.00)], (0.00, 0.00, 0.28), 1.65, 2.10, reverse=True),
    Move("low_right_neck", "Down into the back past the neck.", "sit_lft_1", "right", "low",
         [(THRUST, 0.56, 0.66)], (0.00, -0.04, 0.35), 1.15, 1.37),
    Move("low_left_nape", "By the arm, round into the throat.", "sit_rgt_0", "left", "low",
         [(NECK, 0.70, 1.03)], (0.00, -0.08, 0.17), 1.80, 2.35, around=True),
    Move("low_left_neck", "By the head, into the throat.", "sit_rgt_1", "left", "low",
         [(NECK, 0.53, 1.04)], (0.00, -0.07, 0.38), 1.35, 1.60),
]
