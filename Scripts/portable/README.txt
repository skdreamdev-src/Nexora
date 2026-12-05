NEXORA - eight games you play by moving and speaking
====================================================

START
  Double-click Nexora.exe.
  The first start unpacks the game into %LOCALAPPDATA%\Nexora\App (about 2 GB; a progress
  window shows it, usually one to three minutes). Later starts begin at once. Nothing is
  installed and no administrator rights are needed.

  Windows may say "Windows protected your PC" because the file is not code-signed:
  click "More info", then "Run anyway".

WHAT STARTS WITH IT
  - The game: a hub with eight games (sparring with Tobi, Reflex Lights, Target Range,
    Slip Line, Training Circuit, Goalkeeper, Corner Quiz, Beat Pads).
  - Tobi's voice service: his voice and speech recognition, on this PC only. The microphone
    stays off until you allow it in the game.
  - The webcam tracker. It finds your camera by itself, also one you plug in later. Your
    virtual arms and head then move as you do, at once, with nothing to calibrate; a small
    figure in the lower right shows what the camera sees. Pictures are processed on this PC
    and never stored or sent. Without a camera, play with the keyboard, mouse or a gamepad.
  Everything closes when the game closes.

CONTROLS
  Punch left / right: Q / E or the mouse buttons (gamepad LB / RB)
  Guard: hold Space (LT)        Slip left / right: A / D or the arrows (D-pad)
  Pause: P or Esc (Start)       Type to Tobi: T, Enter to send
  The game shows all controls under "Controls and safety".

IF THE ARMS DO NOT FOLLOW YOU
  - Look at the small figure in the lower right of the game. An arm drawn in colour is one the
    game is moving; a grey arm is not followed, and the line at the bottom of the figure says why.
  - "Arms follow: OFF": Settings > Gameplay > "Arms and head follow you" must be on.
  - Your hands must be in the picture, with light in front of you. Elbows may be outside it,
    but the arms follow best when they are in. 0.7 - 2.5 m from the camera is good; sitting is fine.
  - Close other programs that use the camera (video calls), and allow desktop apps to use it:
    Windows Settings > Privacy & security > Camera.
  - Your left arm moves the right glove? Settings > Gameplay > "Swap left and right".
  - See what the camera sees:  Nexora.exe --nexora-camera-check
  - Two files say what happened; please send them when you report a problem:
      %LOCALAPPDATA%\Nexora\Logs\tracker.log        (what the camera program saw, every 30 s)
      %LOCALAPPDATA%\Nexora\Saved\Logs\ArmsReport.txt (what reached the game, every 10 s)
  The game stutters? Settings > Graphics > Picture quality: Low.

SAFETY
  Clear about 2 x 2 metres with nothing within arm's reach. You never touch anything: punches
  go into the air towards the screen. Warm up, take breaks, stop if anything hurts.

OPTIONAL: FREE AI REPLIES
  Set the environment variable ANTHROPIC_API_KEY before starting and Tobi answers in his own
  words using Claude; without it he answers from his recorded line library.

NEEDS
  Windows 10 or 11 (64-bit), a DirectX 12 graphics card (the picture quality adjusts itself to slower ones),
  about 2.5 GB of free disk space. Webcam and microphone are optional.

WHERE THINGS ARE
  Game files:          %LOCALAPPDATA%\Nexora\App
  Settings and saves:  %LOCALAPPDATA%\Nexora\Saved
  Helper logs:         %LOCALAPPDATA%\Nexora\Logs
  Remove Nexora: delete Nexora.exe and the folder %LOCALAPPDATA%\Nexora.

ADVANCED (command line options of Nexora.exe)
  --nexora-no-voice             do not start the voice service
  --nexora-no-tracking          do not start the webcam tracker
  --nexora-camera-check         only show the camera picture with the detected arms
  --nexora-tracker-args="..."   extra tracker options, e.g. "--camera 1" for the second camera
  --nexora-extract-only         only unpack
  Any other option is passed to the game (for example -windowed -ResX=1280 -ResY=720).

LICENCES
  THIRD_PARTY_NOTICES.txt lists every component and model with its licence, and where to get
  the source code of the GPL components.
