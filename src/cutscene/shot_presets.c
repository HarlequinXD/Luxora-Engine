/* The shot library: shots used in films, each written as a few moments of a camera round its subject.
 *
 * A recipe is moments split by "|". The first says everything; each one after changes only what it names:
 *   az    degrees round the subject from its front (90 = its side, 180 = behind)
 *   el    degrees above it (negative: from below)        ro    the camera tilted over on its side
 *   sz    how much is in the picture, top to bottom, in heights of the subject: 0.3 a close-up, 1.25 all of it
 *   mm    the lens                                       ah    the height aimed at: 0 its feet, 1 the top of its head
 *   sd    where it stands in the picture: -0.2 left of the middle, as a part of the width
 *   pa ti the camera turned aside after aiming: right, up (degrees)
 *   sx sy the camera moved aside without turning: right, up (heights of the subject)
 *   @     when, from 0 to 1 of the shot; left out, the moments are spread evenly
 * Conversations name places between two people instead: px py pz the camera, tx ty tz what it looks at. z runs from the
 * subject (0) to its partner (1); x is to the side and y up, in heights.
 * Before the first moment: sec its length, hand how hand-held, and how it moves: lin evenly, out a fast start, in a fast
 * end. walk: it travels with its subject.
 * solo: places, but for one person: z is then measured from them along the way they face. */
#include "../lx_internal.h"
#include <math.h>
#include <stdlib.h>

typedef struct Recipe { const char *name, *group, *about, *say; } Recipe;
#define G_FRAME "Framing"
#define G_ANGLE "Angles"
#define G_PUSH "Push and Pull"
#define G_ZOOM "Zooms"
#define G_SLIDE "Slides and Pans"
#define G_CRANE "Cranes and Drones"
#define G_ORBIT "Orbits"
#define G_FOLLOW "Follow"
#define G_TALK "Conversation"
#define G_ACTION "Action"
#define G_HORROR "Horror and Suspense"
#define G_REVEAL "Reveals"
#define G_PLACE "Places and Endings"

static const Recipe R[] = {
    /* ---- stills: how much of the subject is in the picture ---- */
    {"Extreme Close-Up", G_FRAME, "Only the eyes. For the moment something is understood", "sec=3 az=8 el=0 sz=.075 mm=100 ah=.935"},
    {"Close-Up", G_FRAME, "The face fills the picture: what they feel is all there is", "sec=3 az=18 el=1 sz=.23 mm=85 ah=.915"},
    {"Medium Close-Up", G_FRAME, "Head and shoulders, the workhorse of every film", "sec=3 az=20 el=2 sz=.44 mm=65 ah=.85"},
    {"Medium Shot", G_FRAME, "From the waist up: face and hands together", "sec=3 az=22 el=3 sz=.62 mm=50 ah=.76"},
    {"Cowboy Shot", G_FRAME, "From mid-thigh, where a holster would be", "sec=3 az=15 el=-4 sz=.82 mm=40 ah=.66"},
    {"Full Shot", G_FRAME, "Head to toe, with a little air around", "sec=3 az=20 el=3 sz=1.3 mm=35 ah=.5"},
    {"Wide Shot", G_FRAME, "The subject and the place it is in", "sec=4 az=25 el=6 sz=2.8 mm=28 ah=.75"},
    {"Extreme Wide Shot", G_FRAME, "A small figure in a big world", "sec=5 az=14 el=9 sz=8 mm=24 ah=1.6"},
    {"Profile", G_FRAME, "Straight from the side", "sec=3 az=90 el=0 sz=.4 mm=85 ah=.88"},
    {"Three-Quarter View", G_FRAME, "Between the front and the side: the most flattering angle", "sec=3 az=42 el=2 sz=.55 mm=65 ah=.8"},
    {"Off to the Left", G_FRAME, "On the left third, with room to look across the picture", "sec=3 az=-25 el=2 sz=.6 mm=50 ah=.76 sd=-.19"},
    {"Off to the Right", G_FRAME, "On the right third, with room to look across the picture", "sec=3 az=25 el=2 sz=.6 mm=50 ah=.76 sd=.19"},
    {"From Behind", G_FRAME, "The back of the head, seeing what they see", "sec=3 az=172 el=4 sz=.6 mm=40 ah=.84 sd=-.12"},
    {"Detail Insert", G_FRAME, "Close on the hands, or something held", "sec=2 az=35 el=10 sz=.2 mm=85 ah=.49 sx=.19"},
    {"Beauty Portrait", G_FRAME, "A long lens from far off, soft and flattering", "sec=4 az=30 el=3 sz=.34 mm=135 ah=.9"},
    /* ---- stills: where it is seen from ---- */
    {"Eye Level", G_ANGLE, "Face to face, as equals", "sec=3 az=12 el=0 sz=.6 mm=50 ah=.84"},
    {"Low Angle", G_ANGLE, "From below: powerful, or threatening", "sec=3 az=20 el=-22 sz=1 mm=32 ah=.72"},
    {"High Angle", G_ANGLE, "From above: small, or in trouble", "sec=3 az=20 el=36 sz=1.5 mm=35 ah=.55"},
    {"Worm's-Eye View", G_ANGLE, "From the ground, looking almost straight up", "sec=3 az=14 el=-52 sz=1.3 mm=20 ah=.75"},
    {"Bird's-Eye View", G_ANGLE, "Straight down from high above", "sec=4 az=0 el=89 sz=2.8 mm=35 ah=.5"},
    {"Overhead Close", G_ANGLE, "Straight down from just above", "sec=3 az=0 el=80 sz=.95 mm=28 ah=.9"},
    {"Dutch Angle", G_ANGLE, "The world tipped over: something is wrong", "sec=3 az=24 el=-4 sz=.75 mm=35 ah=.76 ro=16"},
    {"Dutch Low Angle", G_ANGLE, "Tipped over and from below, for a villain", "sec=3 az=-28 el=-24 sz=1 mm=24 ah=.74 ro=-18"},
    {"Hip Level", G_ANGLE, "From a holster's height, as in a western", "sec=3 az=28 el=-10 sz=1 mm=35 ah=.62"},
    {"Ground Level", G_ANGLE, "The camera resting on the floor", "sec=3 az=32 el=-5 sz=1.7 mm=28 ah=.44"},
    {"Three-Quarter High", G_ANGLE, "From above and to one side, like a strategy game", "sec=3 az=45 el=42 sz=3 mm=50 ah=.4"},
    {"From the Rafters", G_ANGLE, "From a high corner of the room", "sec=4 az=40 el=55 sz=3 mm=20 ah=.5"},
    /* ---- towards and away ---- */
    {"Slow Push In", G_PUSH, "Drifts closer as the moment grows", "sec=5 az=14 el=2 sz=.85 mm=40 ah=.78 | sz=.38 ah=.88"},
    {"Fast Push In", G_PUSH, "Rushes up to the face", "sec=1.2 out az=8 el=1 sz=1.8 mm=32 ah=.7 | sz=.34 ah=.9"},
    {"Creeping Push", G_PUSH, "So slow you feel it before you see it", "sec=9 lin az=10 el=1 sz=.55 mm=50 ah=.84 | sz=.4 ah=.88"},
    {"Push to the Eyes", G_PUSH, "From a close-up right into the eyes", "sec=4 az=6 el=0 sz=.42 mm=85 ah=.88 | sz=.08 ah=.935"},
    {"Push From Behind", G_PUSH, "Comes up behind, towards what they see", "sec=5 az=178 el=5 sz=1.8 mm=32 ah=.7 | sz=.55 ah=.88"},
    {"Low Push In", G_PUSH, "Glides along the ground and looks up at them", "sec=4 az=12 el=-7 sz=2.2 mm=24 ah=.5 | el=-20 sz=.8 ah=.78"},
    {"Push In and Rise", G_PUSH, "From the waist, up to the face", "sec=5 az=20 el=-12 sz=1.2 mm=35 ah=.45 | el=2 sz=.45 ah=.86"},
    {"Push Past the Shoulder", G_PUSH, "Slips past them, out to what they are looking at", "sec=5 az=165 el=4 sz=1 mm=32 ah=.84 sd=-.1 | az=150 sz=.45 sd=-.42"},
    {"Slow Pull Out", G_PUSH, "Leaves them alone with it", "sec=5 az=14 el=2 sz=.38 mm=40 ah=.88 | sz=.95 ah=.76"},
    {"Long Pull Out", G_PUSH, "From the face to the whole place", "sec=7 az=10 el=2 sz=.36 mm=28 ah=.88 | el=10 sz=4.5 ah=.9"},
    {"Fast Pull Out", G_PUSH, "Jerks back, as from a shock", "sec=1 out az=6 el=0 sz=.3 mm=32 ah=.9 | sz=1.6 ah=.7"},
    {"Pull Out and Rise", G_PUSH, "Backs away and up, as if saying goodbye", "sec=6 az=12 el=0 sz=.6 mm=32 ah=.82 | el=32 sz=4 ah=.5"},
    /* ---- the lens alone ---- */
    {"Slow Zoom In", G_ZOOM, "The lens closes in while the camera stands still, as in the seventies", "sec=6 az=16 el=3 sz=1.5 mm=35 ah=.84 | sz=.42 mm=125"},
    {"Slow Zoom Out", G_ZOOM, "Starts on the face and finds out where we are", "sec=7 az=16 el=3 sz=.35 mm=150 ah=.88 | sz=2.19 mm=24"},
    {"Crash Zoom", G_ZOOM, "Slams into the face in a blink", "sec=1.4 out az=10 el=1 sz=1.6 mm=28 ah=.9 | @.35 sz=.3 mm=149 | @1"},
    {"Snap Zoom Out", G_ZOOM, "From the face to everything at once", "sec=1.6 out az=14 el=3 sz=.3 mm=150 ah=.9 | @.3 sz=1.6 mm=28 | @1"},
    {"Three-Step Zoom", G_ZOOM, "Closer, closer, closer: three punches", "sec=2.4 az=8 el=0 sz=1.4 mm=30 ah=.9 | @.2 | @.28 sz=.76 mm=55 | @.52 | @.6 sz=.44 mm=95 | @.84 | @.92 sz=.26 mm=161 | @1"},
    {"Dolly Zoom In", G_ZOOM, "They stay the same size while the world behind stretches away", "sec=4 az=6 el=1 sz=.5 mm=90 ah=.86 | mm=18"},
    {"Dolly Zoom Out", G_ZOOM, "They stay the same size while the world behind closes in", "sec=4 az=6 el=1 sz=.5 mm=18 ah=.86 | mm=90"},
    /* ---- sideways ---- */
    {"Slide Left", G_SLIDE, "Glides to the left", "sec=4 lin az=10 el=2 sz=.9 mm=40 ah=.74 sx=.35 | sx=-.35"},
    {"Slide Right", G_SLIDE, "Glides to the right", "sec=4 lin az=-10 el=2 sz=.9 mm=40 ah=.74 sx=-.35 | sx=.35"},
    {"Slow Drift", G_SLIDE, "Barely moves, just enough to be alive", "sec=7 lin az=16 el=2 sz=.6 mm=50 ah=.8 sx=-.06 | sx=.06"},
    {"Slide and Push", G_SLIDE, "Sideways and closer at once", "sec=5 az=34 el=3 sz=1.3 mm=35 ah=.7 sx=-.5 | az=16 sz=.6 ah=.82 sx=0"},
    {"Slide In From Nothing", G_SLIDE, "An empty picture, then they slide into it", "sec=4 az=12 el=2 sz=.8 mm=40 ah=.76 sx=-1.5 | sx=0"},
    {"Pan Across", G_SLIDE, "Turns past them and on", "sec=5 lin az=15 el=3 sz=1.8 mm=35 ah=.7 pa=-34 | pa=34"},
    {"Pan to Them", G_SLIDE, "Looks round the place, and stops on them", "sec=4 az=15 el=3 sz=1.5 mm=40 ah=.7 pa=-60 | pa=0"},
    {"Whip Pan", G_SLIDE, "Snaps round to them in a blur", "sec=1.2 out az=14 el=1 sz=.6 mm=45 ah=.82 pa=-85 | @.3 pa=0 | @1"},
    {"Whip Pan Away", G_SLIDE, "Snaps away from them: cut to another whip", "sec=1.4 in az=14 el=1 sz=.6 mm=45 ah=.82 pa=0 | @.7 | @1 pa=95"},
    {"Tilt Up", G_SLIDE, "Starts at the ground and looks up to the face", "sec=4 az=14 el=-6 sz=.7 mm=40 ah=.86 ti=-29 | ti=0"},
    {"Tilt Down", G_SLIDE, "From the sky down to them", "sec=4 az=18 el=-5 sz=1.3 mm=32 ah=.6 ti=42 | ti=0"},
    {"Pedestal Up", G_SLIDE, "Rises straight up, level all the way", "sec=5 az=18 el=0 sz=.5 mm=50 ah=.25 | ah=.88"},
    {"Pedestal Down", G_SLIDE, "Sinks straight down, from the face to the hands", "sec=5 az=18 el=0 sz=.45 mm=50 ah=.88 | ah=.46"},
    {"Passing By", G_SLIDE, "As if seen from a passing car", "sec=3 lin az=0 el=2 sz=2 mm=28 ah=.6 sx=-3 | sx=3"},
    /* ---- up in the air ---- */
    {"Crane Up", G_CRANE, "Lifts off, looking down at them", "sec=6 az=16 el=4 sz=1.3 mm=32 ah=.6 | el=46 sz=3.2 ah=.5"},
    {"Crane Down", G_CRANE, "Comes down out of the air to meet them", "sec=6 az=20 el=48 sz=3.6 mm=32 ah=.5 | el=2 sz=.9 ah=.74"},
    {"Up and Over", G_CRANE, "Over their head, to the other side", "sec=6 az=0 el=6 sz=1.6 mm=28 ah=.7 | az=50 el=58 sz=2 | az=130 el=58 | az=178 el=6 sz=1.3"},
    {"Jib Sweep", G_CRANE, "Swings round and down in one curve", "sec=6 az=75 el=38 sz=3 mm=32 ah=.5 | az=18 el=3 sz=.9 ah=.74"},
    {"Drone Rise", G_CRANE, "Straight up until they are a dot", "sec=7 in az=0 el=80 sz=1.6 mm=28 ah=.5 | el=88 sz=14"},
    {"Drone Fly-In", G_CRANE, "From far away and high up, right to them", "sec=7 az=30 el=28 sz=12 mm=24 ah=1 | az=14 el=4 sz=1.1 ah=.7"},
    {"Drone Pull Away", G_CRANE, "Backwards and up, until the land is all there is", "sec=8 in az=10 el=4 sz=1.1 mm=24 ah=.7 | az=22 el=26 sz=14 ah=1"},
    {"Drone Flyover", G_CRANE, "Passes over their head and on across the land", "sec=6 lin solo mm=24 px=.3 py=3.4 pz=-9 tx=.3 ty=.3 tz=-1 | pz=6 tz=14"},
    {"Helicopter Circle", G_CRANE, "Wide, high and round", "sec=10 lin az=-60 el=34 sz=8 mm=35 ah=.8 | az=0 | az=60"},
    {"Top-Down Spin", G_CRANE, "Straight down, slowly turning", "sec=7 lin az=0 el=88 sz=2.6 mm=35 ah=.6 ro=-50 | ro=50 sz=3.4"},
    {"Swoop", G_CRANE, "Dives in and pulls up in front of them", "sec=3.5 az=50 el=52 sz=7 mm=24 ah=.6 | @.6 az=22 el=6 sz=2 ah=.4 | az=10 el=-8 sz=.75 ah=.78"},
    /* ---- round and round ---- */
    {"Slow Arc", G_ORBIT, "A gentle curve that gives them depth", "sec=6 lin az=-14 el=2 sz=.6 mm=50 ah=.82 | az=16"},
    {"Quarter Orbit", G_ORBIT, "From the front round to the side", "sec=5 az=0 el=3 sz=.8 mm=40 ah=.76 | az=45 | az=90"},
    {"Half Orbit", G_ORBIT, "From behind them round to the face", "sec=6 az=180 el=4 sz=.9 mm=35 ah=.76 | az=90 | az=0 sz=.6 ah=.84"},
    {"Full Circle", G_ORBIT, "All the way round", "sec=8 lin az=0 el=5 sz=1.2 mm=35 ah=.62 | az=90 | az=180 | az=270 | az=360"},
    {"Hero Orbit", G_ORBIT, "Low and close, with the sky behind", "sec=6 lin az=-60 el=-20 sz=.9 mm=24 ah=.74 | az=0 | az=60"},
    {"High Orbit", G_ORBIT, "Looking down while it goes round", "sec=8 lin az=-80 el=38 sz=2.6 mm=35 ah=.5 | az=0 | az=80"},
    {"Closing Spiral", G_ORBIT, "Circles closer and closer", "sec=7 az=-170 el=12 sz=3 mm=32 ah=.6 | az=-100 | az=-40 | az=10 el=1 sz=.4 ah=.88"},
    {"Rising Spiral", G_ORBIT, "Circles up and away", "sec=8 az=0 el=-4 sz=.9 mm=28 ah=.7 | az=90 | az=180 | az=270 el=46 sz=5 ah=.5"},
    {"Dizzy Spin", G_ORBIT, "Round and round, too fast", "sec=4 lin az=0 el=2 sz=.55 mm=28 ah=.84 | az=180 | az=360 | az=540 | az=720"},
    {"Frozen Moment", G_ORBIT, "Rushes round them as if time had stopped, then settles", "sec=4 out az=-150 el=8 sz=1.5 mm=28 ah=.6 | @.25 az=-60 | @.55 az=0 | @1 az=22 el=3 sz=1.2"},
    {"Face to Profile", G_ORBIT, "Turns from the face to the side as they make up their mind", "sec=5 az=8 el=0 sz=.34 mm=85 ah=.9 | az=84"},
    /* ---- with somebody on the move ---- */
    {"Follow Behind", G_FOLLOW, "Walks along behind them", "sec=5 hand=.15 walk az=176 el=8 sz=1.3 mm=32 ah=.7"},
    {"Lead the Way", G_FOLLOW, "Backs away in front as they walk", "sec=5 hand=.12 walk az=10 el=1 sz=.62 mm=40 ah=.8"},
    {"Walk Beside", G_FOLLOW, "Keeps pace at their side", "sec=5 hand=.08 walk az=90 el=2 sz=1.25 mm=40 ah=.56 sd=-.12"},
    {"Close Beside", G_FOLLOW, "Their face in profile as they go", "sec=5 hand=.15 walk az=78 el=0 sz=.38 mm=75 ah=.88 sd=-.12"},
    {"Over-the-Shoulder Follow", G_FOLLOW, "Close behind, like a third-person game", "sec=5 hand=.15 walk az=164 el=7 sz=.72 mm=32 ah=.86 sd=-.17"},
    {"Follow the Feet", G_FOLLOW, "Only the boots, along the ground", "sec=4 hand=.1 walk az=140 el=3 sz=.42 mm=32 ah=.14"},
    {"Follow From Above", G_FOLLOW, "Floats along over them", "sec=6 walk az=180 el=62 sz=3.4 mm=35 ah=.5"},
    {"Orbit While Walking", G_FOLLOW, "Circles them as they walk", "sec=7 lin hand=.1 walk az=150 el=4 sz=.95 mm=32 ah=.74 | az=85 | az=20"},
    {"Chase", G_FOLLOW, "Running after them, barely keeping up", "sec=4 hand=.85 walk az=172 el=6 sz=1.1 mm=24 ah=.72 | az=165 sz=.85 | az=178 sz=1.2"},
    {"Let Them Go", G_FOLLOW, "Falls behind and lets them walk away", "sec=6 walk az=178 el=5 sz=.9 mm=35 ah=.76 | el=12 sz=4.5 ah=.8"},
    {"Overtake", G_FOLLOW, "From behind, past them, to see the face", "sec=6 hand=.12 walk az=175 el=4 sz=.9 mm=32 ah=.76 | az=95 | az=12 sz=.55 ah=.84"},
    /* ---- two people ---- */
    {"Over the Shoulder", G_TALK, "Past the partner's shoulder, to the subject's face", "sec=4 mm=50 px=.28 py=.94 pz=1.42 tx=-.03 ty=.87 tz=0"},
    {"Over the Other Shoulder", G_TALK, "The answer: past the subject's shoulder, to the partner's face", "sec=4 mm=50 px=.28 py=.94 pz=-.42 tx=-.03 ty=.87 tz=1"},
    {"Two-Shot", G_TALK, "Both of them, side by side in the picture", "sec=4 mm=40 px=1.02 py=.84 pz=.5 tx=0 ty=.8 tz=.5"},
    {"Wide Two-Shot", G_TALK, "Both of them, head to toe", "sec=4 mm=32 px=2.1 py=.75 pz=.5 tx=0 ty=.52 tz=.5"},
    {"Single", G_TALK, "The subject alone, as the partner sees them", "sec=3 mm=75 px=.16 py=.93 pz=1 tx=0 ty=.87 tz=0"},
    {"Answering Single", G_TALK, "The partner alone, as the subject sees them", "sec=3 mm=75 px=.16 py=.93 pz=0 tx=0 ty=.87 tz=1"},
    {"Close Reaction", G_TALK, "Right in on the face as they take it in", "sec=3 mm=110 px=.2 py=.93 pz=1 tx=0 ty=.91 tz=0 | px=.17 pz=.88"},
    {"Conversation Push", G_TALK, "Over the shoulder, slowly leaving the partner out of it", "sec=6 mm=50 px=.34 py=.95 pz=1.5 tx=-.03 ty=.86 tz=0 | px=.18 py=.93 pz=.72 tx=0 ty=.89"},
    {"Two-Shot Push", G_TALK, "Both of them, drawing closer as it gets serious", "sec=6 mm=40 px=1.9 py=.82 pz=.5 tx=0 ty=.66 tz=.5 | px=1.05 py=.86 ty=.82"},
    {"Round the Table", G_TALK, "Circles both of them as they talk", "sec=8 lin mm=35 px=1.5 py=.95 pz=1.25 tx=0 ty=.78 tz=.5 | px=1.8 pz=.5 | px=1.5 pz=-.25"},
    {"Look From One to the Other", G_TALK, "Turns from the speaker to the listener", "sec=3.5 mm=55 px=1.05 py=.9 pz=.5 tx=0 ty=.85 tz=.06 | @.25 | @.75 tz=.94 | @1"},
    {"Across the Line", G_TALK, "Glides from one shoulder to the other: the tables have turned", "sec=5 mm=40 px=.45 py=.95 pz=1.5 tx=0 ty=.85 tz=.1 | px=-.45"},
    {"Face-Off", G_TALK, "Low between two enemies", "sec=4 mm=24 px=1 py=.28 pz=.5 tx=0 ty=.66 tz=.5 | px=.85 py=.22"},
    {"Spying on Them", G_TALK, "Two people far off through a long lens", "sec=5 hand=.45 mm=120 px=5.5 py=1.3 pz=1.3 tx=0 ty=.72 tz=.5"},
    /* ---- fast ---- */
    {"Hero Shot", G_ACTION, "Low and rushing in: here they are", "sec=2 out az=16 el=-12 sz=2.2 mm=20 ah=.5 | el=-26 sz=.95 ah=.74"},
    {"Hero Landing", G_ACTION, "Slams to the ground with them, then looks up", "sec=2.2 out hand=.3 az=24 el=24 sz=2.4 mm=22 ah=.4 | @.25 el=-3 sz=1.3 ah=.4 | el=-20 sz=1 ah=.68"},
    {"In the Fight", G_ACTION, "Hand-held and too close", "sec=3 hand=1 az=35 el=2 sz=.8 mm=28 ah=.74 | az=10 sz=.62 | az=-22 sz=.85"},
    {"Circle the Fight", G_ACTION, "Hand-held, circling for an opening", "sec=5 lin hand=.6 az=-80 el=4 sz=1.5 mm=28 ah=.6 | az=0 | az=80"},
    {"Ready to Draw", G_ACTION, "The hand by the holster, then the eyes", "sec=3 az=28 el=2 sz=.26 mm=85 ah=.48 sx=.19 | @.45 | @.6 az=14 sz=.085 ah=.935 sx=0 | @1"},
    {"Slam to the Face", G_ACTION, "Across the whole room in an instant", "sec=1.5 out az=6 el=3 sz=5 mm=24 ah=.8 | @.3 el=0 sz=.34 ah=.9 | @1 sz=.31"},
    {"Shock Wave", G_ACTION, "Thrown backwards, tipping over", "sec=1.6 out hand=.7 az=10 el=0 sz=.7 mm=24 ah=.76 | @.5 el=-6 sz=2.6 ah=.7 ro=13 | @1 sz=2.8 ro=9"},
    {"Power Up", G_ACTION, "Spirals up from the ground", "sec=4 in az=-120 el=-14 sz=1.5 mm=22 ah=.3 | az=-40 | az=40 el=-18 sz=1 ah=.72"},
    {"Leap Over", G_ACTION, "Jumps clean over them", "sec=1.8 lin az=0 el=8 sz=1.6 mm=22 ah=.7 | az=40 el=60 | az=140 el=60 | az=178 el=6"},
    {"Skid Past", G_ACTION, "Slides past along the ground", "sec=1.8 out az=70 el=-4 sz=1.7 mm=20 ah=.45 ro=-9 | az=-35 el=-9 ro=6"},
    /* ---- nobody is safe ---- */
    {"The Watcher", G_HORROR, "From far off, through a long lens. Somebody is there", "sec=6 hand=.5 az=35 el=3 sz=1.5 mm=150 ah=.6 sd=.14"},
    {"Right Behind You", G_HORROR, "Creeps up on them from behind", "sec=6 hand=.3 in az=176 el=3 sz=2.2 mm=28 ah=.66 | az=172 sz=.42 ah=.9"},
    {"Too Much Empty Space", G_HORROR, "They are pushed to the edge. What is the rest of the picture for?", "sec=5 lin az=20 el=2 sz=.72 mm=40 ah=.72 sd=-.3 | sz=.66"},
    {"Something Behind Them", G_HORROR, "Holds on the face, then slides aside to show what's behind", "sec=5 az=4 el=1 sz=.42 mm=40 ah=.86 sd=0 | @.45 | sd=-.3 sz=.5"},
    {"Jump Scare", G_HORROR, "Nothing. Nothing. Then right in the face", "sec=3 in az=4 el=0 sz=1.3 mm=28 ah=.82 | @.8 sz=1.2 | @.86 sz=.2 ah=.92 | @1 sz=.18"},
    {"The World Tips", G_HORROR, "Slowly leans over as it goes wrong", "sec=6 az=12 el=-2 sz=.6 mm=32 ah=.82 | el=-8 sz=.48 ro=24"},
    {"Under the Bed", G_HORROR, "From the floor, hardly daring to breathe", "sec=5 hand=.35 az=30 el=-1 sz=1.1 mm=24 ah=.18"},
    {"From the Ceiling", G_HORROR, "Something up there is looking down", "sec=6 hand=.2 az=160 el=70 sz=3 mm=20 ah=.6 ro=12 | az=185 el=78 sz=2.2 ro=-16"},
    {"Upside Down", G_HORROR, "Turns the right way up, slowly", "sec=5 az=8 el=1 sz=.6 mm=32 ah=.82 ro=180 | ro=90 | ro=0"},
    {"Sinking Feeling", G_HORROR, "Sinks to the floor as they look up", "sec=5 az=10 el=8 sz=.7 mm=28 ah=.82 | el=-34 sz=1 ah=.78"},
    {"Found Footage", G_HORROR, "A shaking camera in somebody's hands", "sec=5 hand=1 az=14 el=2 sz=.9 mm=28 ah=.78 | az=6 sz=.6 pa=7 ti=-5 | az=16 sz=.5 pa=-4 ti=3 | az=10 sz=.75 pa=0 ti=0"},
    {"Security Camera", G_HORROR, "From a high corner, turning to and fro", "sec=8 az=38 el=38 sz=3 mm=20 ah=.4 pa=-22 | @.35 pa=18 | @.5 | @.85 pa=-22 | @1"},
    {"Doll's Eye", G_HORROR, "Very low, very wide and far too close", "sec=4 lin az=0 el=-28 sz=.7 mm=16 ah=.82 | sz=.58 ro=5"},
    {"Losing Their Mind", G_HORROR, "The face stays still while everything else falls away, tipping", "sec=5 az=5 el=0 sz=.36 mm=80 ah=.89 | mm=18 ro=-12"},
    /* ---- who is it? ---- */
    {"Boots to Face", G_REVEAL, "Starts at the boots and rises to the face", "sec=5 az=14 el=-2 sz=.36 mm=50 ah=.1 | ah=.9"},
    {"Turn to the Face", G_REVEAL, "From the back of the head round to who it is", "sec=5 az=178 el=1 sz=.42 mm=50 ah=.88 | az=95 | az=14 sz=.34"},
    {"Rise Behind Them", G_REVEAL, "Up over their shoulders, and there is the view", "sec=6 az=180 el=-8 sz=1 mm=28 ah=.5 | el=20 sz=2.4 ah=1.05"},
    {"Eye to World", G_REVEAL, "From one eye to everything around them", "sec=7 in az=4 el=0 sz=.08 mm=32 ah=.935 | az=12 el=12 sz=7 ah=1.1"},
    {"Out of the Sky", G_REVEAL, "From the clouds down to one person", "sec=6 az=24 el=60 sz=18 mm=24 ah=.5 | az=10 el=3 sz=.7 ah=.8"},
    {"Look Up at It", G_REVEAL, "For something huge: the top comes last", "sec=5 az=12 el=-26 sz=1.1 mm=20 ah=.55 ti=-34 | ti=8"},
    {"Step Into the Light", G_REVEAL, "A figure far off comes up close through the lens", "sec=5 az=0 el=0 sz=2.6 mm=50 ah=.6 | sz=.55 mm=135 ah=.82"},
    {"Side Entrance", G_REVEAL, "Slides round from the side to stop in front", "sec=4 out az=100 el=0 sz=.7 mm=35 ah=.8 sx=-.6 | az=10 sz=.52 ah=.84 sx=0"},
    /* ---- beginnings and ends ---- */
    {"Establishing Shot", G_PLACE, "Where are we? Wide, high and slowly closing in", "sec=6 lin az=32 el=16 sz=11 mm=28 ah=1.6 | sz=9"},
    {"Landscape Pan", G_PLACE, "Slowly across the whole view", "sec=9 lin az=160 el=7 sz=9 mm=28 ah=2 pa=-36 | pa=36"},
    {"Lonely Figure", G_PLACE, "Tiny, at the bottom of a big sky", "sec=6 lin az=150 el=-1 sz=7 mm=40 ah=2.6 sd=.2 | sd=.17"},
    {"Long-Lens Distance", G_PLACE, "From very far away, so near and far are squeezed together", "sec=5 lin az=10 el=4 sz=3.4 mm=180 ah=.9 | sz=3"},
    {"Title Card", G_PLACE, "Off to one side, with room for the words", "sec=5 lin az=-28 el=-3 sz=1.1 mm=32 ah=.66 sd=.25 | sz=1"},
    {"Into the Distance", G_PLACE, "From behind, further and further away", "sec=7 in az=176 el=4 sz=1 mm=35 ah=.76 | el=9 sz=8 ah=1.3"},
    {"The End", G_PLACE, "Up, back and round, and the film is over", "sec=9 in az=10 el=2 sz=.7 mm=28 ah=.8 | az=17 el=14 sz=3.5 | az=24 el=34 sz=14 ah=.8"},
    {"Time Passes", G_PLACE, "Perfectly still and very wide, for clouds and shadows to move", "sec=8 az=24 el=5 sz=6 mm=24 ah=2"},
};
#define COUNT ((int)LX_ARRAY_COUNT(R))

enum { AZ, EL, SZ, MM, AH, SD, RO, PA, TI, SX, SY, PX, PY, PZ, TX, TY, TZ, FIELDS };
static const char *const FIELD[FIELDS] = {"az", "el", "sz", "mm", "ah", "sd", "ro", "pa", "ti", "sx", "sy", "px", "py", "pz", "tx", "ty", "tz"};
#define MOMENTS 10
typedef struct Plan {
    float seconds, hand;
    bool places, solo, walk;   /* places: px... rather than az... */
    int pace;                  /* 0 eases both ends, 1 even, 2 a fast start, 3 a fast end */
    int n;
    float t[MOMENTS], v[MOMENTS][FIELDS];
} Plan;

static void read_plan(int preset, Plan *p) {
    memset(p, 0, sizeof *p);
    p->seconds = 4;
    p->n = 1;
    for (int i = 0; i < MOMENTS; i++) p->t[i] = -1;
    p->v[0][SZ] = 1;
    p->v[0][MM] = 35;
    p->v[0][AH] = 0.7f;
    char text[320];
    lx_strcpy(text, sizeof text, R[preset].say);
    for (char *w = text; *w;) {
        while (*w == ' ') w++;
        char *end = w;
        while (*end && *end != ' ') end++;
        bool last = !*end;
        *end = 0;
        float *v = p->v[p->n - 1];
        char *eq = strchr(w, '=');
        if (!strcmp(w, "|")) {
            if (p->n < MOMENTS) { memcpy(p->v[p->n], v, sizeof p->v[0]); p->n++; }
        } else if (*w == '@') p->t[p->n - 1] = (float)atof(w + 1);
        else if (!strcmp(w, "walk")) p->walk = true;
        else if (!strcmp(w, "solo")) p->solo = true;
        else if (!strcmp(w, "lin")) p->pace = 1;
        else if (!strcmp(w, "out")) p->pace = 2;
        else if (!strcmp(w, "in")) p->pace = 3;
        else if (eq) {
            *eq = 0;
            float x = (float)atof(eq + 1);
            if (!strcmp(w, "sec")) p->seconds = x;
            else if (!strcmp(w, "hand")) p->hand = x;
            else for (int f = 0; f < FIELDS; f++) if (!strcmp(w, FIELD[f])) { v[f] = x; if (f >= PX) p->places = true; }
        }
        w = last ? end : end + 1;
    }
    for (int i = 0; i < p->n; i++) if (p->t[i] < 0) p->t[i] = p->n > 1 ? (float)i / (float)(p->n - 1) : 0;
}

/* everything about the camera at a moment: each number glides through its own moments */
static void plan_at(const Plan *p, float t, float *out) {
    static const float ends[4][2] = {{0, 0}, {1, 1}, {2.6f, 0}, {0, 2.6f}};
    if (p->n < 2) { memcpy(out, p->v[0], sizeof p->v[0]); return; }
    LxShotRow *row = lx_alloc(sizeof *row);
    for (int f = 0; f < FIELDS; f++) {
        row->count = p->n;
        for (int i = 0; i < p->n; i++) {
            memset(&row->keys[i], 0, sizeof row->keys[i]);
            row->keys[i].time = p->t[i];
            /* the lens and the size of the picture grow by multiplying: halving twice should look as fast both times */
            row->keys[i].v.x = f == MM || f == SZ ? logf(p->v[i][f]) : p->v[i][f];
        }
        row->keys[0].out.kind = row->keys[p->n - 1].in.kind = LX_SLOPE_CHORD;
        row->keys[0].out.v.x = ends[p->pace][0];
        row->keys[p->n - 1].in.v.x = ends[p->pace][1];
        float x = lx_shot_row_at(row, t, NULL).x;
        out[f] = f == MM || f == SZ ? expf(x) : x;
    }
    lx_free(row);
}

typedef struct Stage { LxVec3 base, mate; float h, front, apart, wide; bool places; const LxShotSetup *set; } Stage;

static LxVec3 heading(float deg) { return lx_v3(-sinf(deg * LX_DEG2RAD), 0, cosf(deg * LX_DEG2RAD)); }   /* clockwise from +Z */

static LxShotPose camera_at(const Stage *g, const float *v, LxVec3 *aimed) {
    float flip = g->set->flip ? -1.0f : 1.0f, h = g->h;
    LxVec3 up = lx_v3(0, 1, 0), pos, aim;
    LxShotPose p;
    p.lens_mm = lx_clampf(v[MM], 8, 400);
    if (g->places) {   /* between two people */
        LxVec3 z = lx_sub3(g->mate, g->base);
        float lift = z.y;
        z.y = 0;
        z = lx_len3(z) > 0.01f ? lx_norm3(z) : heading(g->front);
        LxVec3 x = lx_cross3(up, z);
        float side = lx_maxf(h, 0.62f * g->apart) * g->set->size, back = (v[PZ] - 0.5f) * (v[PZ] < 0 || v[PZ] > 1 ? g->set->size : 1) + 0.5f;
        pos = lx_add3(lx_madd3(lx_madd3(g->base, z, back * g->apart), x, v[PX] * side * flip), lx_v3(0, v[PY] * h + lift * lx_clampf(v[PZ], 0, 1), 0));
        aim = lx_add3(lx_madd3(lx_madd3(g->base, z, v[TZ] * g->apart), x, v[TX] * h * flip), lx_v3(0, v[TY] * h + lift * lx_clampf(v[TZ], 0, 1), 0));
    } else {
        float half = tanf(lx_lens_to_fov(p.lens_mm) * 0.5f * LX_DEG2RAD), tall = v[SZ] * h * g->wide * g->set->size;
        float dist = tall * 0.5f / half, el = v[EL] * LX_DEG2RAD;
        LxVec3 dir = heading(g->front + g->set->turn + v[AZ] * flip);
        LxVec3 at = lx_add3(g->base, lx_v3(0, v[AH] * h, 0));
        pos = lx_madd3(lx_madd3(at, dir, dist * cosf(el)), up, dist * sinf(el));
        aim = at;
        float floor = g->base.y + 0.07f * h;   /* never under the ground: closer and lower instead */
        if (pos.y < floor) pos.y = floor;
    }
    *aimed = aim;
    LxVec3 to = lx_sub3(aim, pos);
    /* straight up or down has no "up" of its own: the top of the picture is then the way the subject faces */
    LxQuat q = lx_quat_look(to, fabsf(lx_norm3(to).y) > 0.999f ? heading(g->front + g->set->turn) : up);
    p.euler = lx_quat_to_euler_deg(q);
    LxVec3 right = lx_quat_rotate(q, lx_v3(-1, 0, 0)), high = lx_quat_rotate(q, lx_v3(0, 1, 0));
    float width = v[SZ] * h * g->set->size * 2.35f;
    pos = lx_madd3(lx_madd3(pos, right, (v[SX] * h - v[SD] * width) * flip), high, v[SY] * h);
    p.position = pos;
    p.euler.y += v[PA] * flip;
    p.euler.x = lx_clampf(p.euler.x + v[TI], -90, 90);
    p.euler.z = v[RO] * flip;
    return p;
}

/* ======================================================================
 *  asking about them
 * ====================================================================== */
int lx_shot_preset_count(void) { return COUNT; }
static const Recipe *recipe(int i) { return &R[lx_clampi(i, 0, COUNT - 1)]; }
const char *lx_shot_preset_name(int i) { return recipe(i)->name; }
const char *lx_shot_preset_group(int i) { return recipe(i)->group; }
const char *lx_shot_preset_about(int i) { return recipe(i)->about; }
int lx_shot_preset_find(const char *name) {
    for (int i = 0; name && i < COUNT; i++) if (!strcmp(R[i].name, name)) return i;
    return -1;
}
float lx_shot_preset_seconds(int i) { Plan p; read_plan(lx_clampi(i, 0, COUNT - 1), &p); return p.seconds; }
int lx_shot_preset_people(int i) { Plan p; read_plan(lx_clampi(i, 0, COUNT - 1), &p); return p.places && !p.solo ? 2 : 1; }
bool lx_shot_preset_walks(int i) { Plan p; read_plan(lx_clampi(i, 0, COUNT - 1), &p); return p.walk; }

/* ======================================================================
 *  who it films
 * ====================================================================== */
static void grow(LxScene *s, LxEntity e, LxAabb *box) {
    const LxEntityData *d = lx_entity_data(s, e);
    if (!d || !d->active) return;
    LxMeshRenderer *m = lx_get_mesh(s, e);
    LxAnimator *a = lx_get_animator(s, e);
    LxAabb b = lx_aabb_empty();
    bool has = false;
    if (a && a->model[0]) { LxModel *k = lx_asset_model(a->model); if (k) { b = lx_model_bounds(k); has = true; } }
    else if (m && m->mesh[0]) { LxMesh *k = lx_asset_mesh(m->mesh); if (k) { b = lx_mesh_bounds(k); has = true; } }
    if (has && b.max.x >= b.min.x) {
        b = lx_aabb_transform(b, lx_entity_world_matrix(s, e));
        box->min = lx_v3(lx_minf(box->min.x, b.min.x), lx_minf(box->min.y, b.min.y), lx_minf(box->min.z, b.min.z));
        box->max = lx_v3(lx_maxf(box->max.x, b.max.x), lx_maxf(box->max.y, b.max.y), lx_maxf(box->max.z, b.max.z));
    }
    for (LxEntity c = lx_entity_first_child(s, e); c; c = lx_entity_next_sibling(s, c)) grow(s, c, box);
}
static bool stand(LxScene *s, const char *name, LxVec3 *at, float *height, LxEntity *who) {
    LxEntity e = name[0] ? lx_entity_find(s, name) : 0;
    if (who) *who = e;
    if (!e) return false;
    LxAabb b = {{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
    grow(s, e, &b);
    LxVec3 p = lx_entity_world_position(s, e);
    if (b.max.x < b.min.x || !(b.max.y - b.min.y > 0.02f)) { *at = p; *height = 1.8f; return true; }   /* nothing to see: a person's height */
    bool person = lx_find_animator(s, e) || lx_get_character(s, e);
    *at = person ? lx_v3(p.x, b.min.y, p.z) : lx_v3((b.min.x + b.max.x) * 0.5f, b.min.y, (b.min.z + b.max.z) * 0.5f);
    /* a long or flat thing needs room for its width too */
    *height = person ? b.max.y - b.min.y : lx_maxf(b.max.y - b.min.y, 0.45f * lx_maxf(b.max.x - b.min.x, b.max.z - b.min.z));
    return true;
}
static float bearing(LxVec3 d) { return atan2f(-d.x, d.z) * LX_RAD2DEG; }

void lx_shot_place(LxScene *s, LxShot *h, const LxShotPose *from) {
    LxShotSetup *u = &h->setup;
    if (!(u->size > 0.05f)) u->size = 1;
    LxEntity who = 0;
    LxVec3 at = u->at;
    float tall = u->height > 0.02f ? u->height : 1.8f;
    bool named = stand(s, u->subject, &at, &tall, &who);
    if (!named && !u->placed && from) {   /* nobody chosen: whatever is in the middle of the picture */
        LxRay r = {from->position, lx_quat_rotate(lx_quat_euler_deg(from->euler), lx_v3(0, 0, 1))};
        float d = 5;
        tall = 1.8f;
        LxEntity hit = lx_scene_raycast(s, r, 60, &d), whole = hit;
        for (LxEntity q = hit; q; q = lx_entity_parent(s, q)) if (lx_find_animator(s, q) == q || lx_get_character(s, q)) whole = q;   /* a person, not their hat */
        LxVec3 stands;
        float high = 0;
        const char *name = whole ? lx_entity_name(s, whole) : "";
        if (whole && lx_entity_find(s, name) == whole && stand(s, name, &stands, &high, &who) && high > 0.1f && high < 12) {
            lx_strcpy(u->subject, sizeof u->subject, name);   /* a thing: the shot is of that */
            at = stands;
            tall = high;
        } else {   /* the ground, a long wall, or nothing: somebody who might be standing there */
            at = lx_madd3(r.origin, r.dir, hit ? lx_maxf(d - 0.3f, 0.5f) : 5);
            LxRay down = {lx_add3(at, lx_v3(0, 0.3f, 0)), {0, -1, 0}};
            at.y = lx_scene_raycast(s, down, 30, &d) ? down.origin.y - d : at.y - 0.75f * tall;
        }
    }
    if (!u->placed) {   /* people face where they face; anything else faces the camera it is seen from */
        bool person = who && (lx_find_animator(s, who) || lx_get_character(s, who));
        LxVec3 f = person || !from ? lx_quat_rotate(who ? lx_entity_world_rotation(s, who) : lx_quat_identity(), lx_v3(0, 0, 1)) : lx_sub3(from->position, at);
        f.y = 0;
        u->front = lx_len3(f) > 1e-3f ? bearing(f) : 0;
    }
    u->at = at;
    u->height = lx_clampf(tall, 0.05f, 1000);
    float other;
    if (!stand(s, u->partner, &u->partner_at, &other, NULL)) u->partner_at = lx_madd3(at, heading(u->front + u->turn), 0.85f * u->height);
    u->placed = true;
}

/* nearer, with a wider lens, when something solid is in the way: the picture stays the same size */
static float room(LxScene *s, const LxShotSetup *u, const Plan *p, const Stage *g) {
    if (!s || p->places || p->walk || p->v[0][SZ] > 3) return 1;
    LxEntity who = u->subject[0] ? lx_entity_find(s, u->subject) : 0;
    float best = 1;
    for (int i = 0; i <= 8; i++) {
        float v[FIELDS];
        plan_at(p, (float)i / 8, v);
        LxVec3 aim;
        LxShotPose c = camera_at(g, v, &aim);
        LxVec3 to = lx_sub3(c.position, aim);
        float d = lx_len3(to), skip = 0.45f * g->h, hit = 0;
        if (d <= skip) continue;
        LxVec3 dir = lx_scale3(to, 1 / d);
        LxEntity e = 0;
        for (int tries = 0; tries < 6 && d > skip; tries++) {
            LxRay r = {lx_madd3(aim, dir, skip), dir};
            e = lx_scene_raycast(s, r, d - skip + 0.1f * g->h, &hit);
            bool self = false;
            for (LxEntity q = e; q; q = lx_entity_parent(s, q)) self |= q == who;
            if (!self) break;
            skip += hit + 0.02f * g->h;   /* out of the subject itself */
            e = 0;
        }
        if (e) best = lx_minf(best, lx_maxf(skip + hit - 0.1f * g->h, skip) / d);
    }
    return lx_clampf(best, 0.35f, 1);
}

bool lx_shot_use_preset(LxScene *s, LxShot *h, int preset, float film_aspect) {
    if (preset < 0 || preset >= COUNT) return false;
    Plan *p = lx_alloc(sizeof *p);
    read_plan(preset, p);
    LxShotSetup *u = &h->setup;
    if (!(u->size > 0.05f)) u->size = 1;
    Stage g = {u->at, u->partner_at, u->height > 0.02f ? u->height : 1.8f, u->front, 0, 1, p->places, u};
    if (p->solo) g.mate = lx_madd3(g.base, heading(g.front + u->turn), 0.85f * g.h);
    LxVec3 between = lx_sub3(g.mate, g.base);
    between.y = 0;
    g.apart = lx_clampf(lx_len3(between), 0.3f * g.h, 40 * g.h);
    g.wide = film_aspect > 16.0f / 9 ? film_aspect / (16.0f / 9) : 1;   /* the black bars cover the top and bottom */
    float near1 = room(s, u, p, &g);
    for (int i = 0; near1 < 1 && i < p->n; i++) p->v[i][MM] = lx_maxf(p->v[i][MM] * near1, 12);
    enum { N = 121 };
    static float t[N];
    static LxShotPose c[N];
    int n = p->n < 2 ? 1 : N;
    for (int i = 0; i < n; i++) {
        float v[FIELDS], k = (float)i / (N - 1);
        LxVec3 aim;
        plan_at(p, k, v);
        t[i] = k * h->length;
        c[i] = camera_at(&g, v, &aim);
    }
    for (int r = 0; r < LX_SHOT_ROWS; r++) h->rows[r].count = 0;
    h->a = c[0];
    h->b = c[n - 1];
    h->move = n > 1 ? LX_SHOT_KEYS : LX_SHOT_STILL;
    h->shake = p->hand;
    if (n > 1) lx_shot_fit(h, t, c, n, 0.006f * g.h, 0.35f);
    h->look_at[0] = 0;
    h->follow = h->look_free = false;
    h->look_offset = lx_v3(0, 0, 0);
    LxEntity who = s && u->subject[0] ? lx_entity_find(s, u->subject) : 0;
    if (p->walk && who) {
        lx_strcpy(h->look_at, sizeof h->look_at, u->subject);
        h->follow = h->look_free = true;
        h->follow_from = lx_entity_world_position(s, who);
    }
    lx_strcpy(u->preset, sizeof u->preset, R[preset].name);
    u->changed = false;
    lx_free(p);
    return true;
}
