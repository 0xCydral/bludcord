# Changes

What people who use Krew will notice, newest first.

## 0.5.0

- **Sharing the screen leaves your ping alone, and keeps its sharpness while a game takes the whole computer.** A share follows how long
  packets wait on your line and gives way before a game or the call notices. A busy computer is no longer taken for a full line, which
  used to make the picture poor for no reason.
- A stream one leaves and watches again shows its picture at once, also when nothing moves in it. Now and then it stayed empty.
- **Calls and streams begin a second sooner.** Joining waited that long for something that had already come.
- **Nobody hears you twice in your stream.** The sound of a shared screen leaves out every program that plays the call: Discord in all its
  versions, Vesktop, Legcord, ArmCord, WebCord, and another copy of Krew.
- When somebody else's stream has the call in it too, Krew notices it after a few seconds, says whose stream it is, and offers to
  silence that stream.
- **Your shared screen looks far better.** It is scaled once and well instead of softly, and 720p at 30 frames may use up to 6 Mbit/s where it
  had 1.9; how much really goes out still follows your line. Small text stays readable.
- **The graphics card does the work of sharing.** On a PC with an NVIDIA card (AMD, Intel and others are built in, but nobody has tried them yet)
  a 1440p window shared in 720p takes about 6 % of a processor core instead of 42, and at the same rate the picture is clearly better. When
  the card cannot, or fails in the middle, the processor goes on without a gap.
- When everybody in the call can take it, a screen goes out in AV1 or H.265, which look better still; it changes by itself when somebody
  comes who cannot.
- **Smooth or Clear**, a new choice when you share: when the line is too narrow, Smooth keeps the frames and makes the picture smaller, for games;
  Clear keeps it sharp and shows fewer frames, for text and desktops.
- What stands still in a shared screen gets sharp within half a second, on a slow line too.
- After a hole in the line a stream you watch goes on sooner: it waits as long as your ping makes sense of, not always 0.6 seconds.
- A camera is asked for a large and quick enough picture first; some gave 1080p at 5 frames.
- **Watching a stream costs less.** A 1440p stream at 60 frames took about 20 ms of the window's time for each picture and now takes one or
  two, so the program stays quick and a game beside it keeps more of its frames.
- **Streams stay sharp when they are shown large.** A 720p stream over a 1440p screen keeps its edges and its small text instead of going soft.
- The soundboard has a loudness of its own, **Soundboard** under Voice and video, in the menu of the headphones and at the top of
  the shelf of sounds. A sound someone plays is heard at their loudness times that one; 0 is silent. "Mute their sounds" in the menu
  of someone in a call silences their soundboard alone, and who is silent for you with "Mute for me" is silent here too.
- Who played which sound is seen for four seconds: on their place in the call, beside their name in the list of channels and in the
  panel at the foot of the list ("Ana: airhorn"). Resting the mouse on the button "Soundboard" names the last three, and when. A right
  click on a sound in the shelf keeps it at hand, and the sounds kept stand first.
- **Nothing on its way is lost at Quit.** A message or upload still being sent when the program ends waits as failed in its
  channel at the next start, can be sent again under the same mark (Discord drops a second copy), and goes away by itself if
  Discord already has it. Quitting lets a short text finish for up to two seconds; the window closes at once, and uploads are
  not waited for.
- **Drafts keep everything.** What you were writing stays in its channel, with its files, their names, marks and descriptions, and the
  message it answered; it comes back after a restart too. A file that went away meanwhile is left out and one line says so. Signing
  out lets go of them.
- **Back to everyone** shrinks to an arrow when the mouse rests, so that it hides little of the picture.
- In a narrow window the head of a page keeps the channel's name for as long as it can: what the channel is about goes first, then the
  search gets narrower, and the signs move closer together.
- A shared window no longer stands still for good while it goes on moving on your own screen.

## 0.4.0

- The messages of a call no longer go when a stream gets large: they stand beside it, with the box to write in. The edge between them can be
  pulled, and a double click puts it back. In a narrow window they take the page, and the call stands small in its corner.
- A sign in the head of the page opens and closes them, as does Ctrl+J. Each channel remembers it. While they are closed the sign counts
  what comes, and what is written passes once at the foot of the call; a click opens the messages.
- **Back to everyone** stands over a stream that has the stage for itself. Escape does the same.
- The two signs at the right say what they do: Larger or Smaller, and Whole window.
- Beside the messages a call uses all of its height: the others stand in rows below the picture, and in a crowd the other streams keep
  their pictures while everybody else has a seat with a name.

## 0.3.0

**bludcord is called Krew now.** Krew is the Polish word for blood, and sounds like the people you call. It goes its own way from here: a name, a
look and releases of its own. Your sign-in, settings and last messages come along at the first start, and the setup removes the program with the
old name. Krew comes from [bludcord](https://github.com/binoverfl0w/bludcord) by binoverfl0w and keeps its licence.

- **Stop watching** leaves someone's screen while the call goes on. It stands beside the buttons of the call, over a screen that has
  the whole window, on the small call in the corner and in the person's menu; before, only a cross on the picture did it, and only
  while the mouse was there. The menu of who shows their screen can also begin watching it.
- The word about a new version is about this one: it no longer leads to the original's releases, which would have put that program in
  the place of this one.

**A new look for `Blood`**

- Laid out as Discord is, in bone on black: the messages take the whole middle, categories fold and have a plus where you may add
  to them, and who is in a voice channel stands under it.
- It has depth. The page lies on a dark ground, the people beside it on the page, and light comes from above: buttons and cards
  stand out, what you write or search in is sunken, and corners are soft.
- Blood is only where it says something. The open channel lies in a pool: it pours
  to the next one behind a heavy drop, up or down.
  The line over what is new hangs in three drops, counts are beads, and the button that hangs up is one large drop. In a call it
  rises behind whoever speaks, as high as they are loud. **Calm** shows all of it at rest.
- What you watch in a call lights the wall behind it.
- A message in which you are called has a ground of its own.
- A call stands over its chat with what you watch large, everybody else in a row under it and the buttons below. Before
  anything is watched all have the same room.
- Everything is set in IBM Plex Sans, as you write it. Only the names of a server and of the open page stand in tall capitals.
- A shared screen over the whole window has its loudness too, and a menu opened there no longer ends it.
- The page for signing in is plain, and every other page is drawn in the same hand.
- Lines and edges are sharp where the display is set to 125 or 150 %.
- Night, Moon and Dawn have the new layout and keep their colours. Teams is as it was.
- Nothing is drawn while nobody can see the window: put away, or behind a game. An idle window draws nothing either.

**Reading**

- All lists glide when the wheel is turned, by the clock and up to 120 times a second. On Windows a notch goes as far as in
  browsers and as many lines as are set in Windows; before, it was a quarter of that.
- A bar over the messages says how many are new and since when. A click goes to the first of them; at its end you mark them as read.
  Farther up, a bar at the foot says what came meanwhile and leads back.
- The inbox at the top right (Ctrl+I) has who mentioned you and what is unread in all servers, with a look at the last words of a
  channel. Mark one channel, one server or everything as read.
- Back and forward work everywhere, with the buttons at the thumb or Alt+Left and Alt+Right.
- Slow mode counts down under the box for writing.
- A server's banner stands above its channels again, under the server's name; in a low window it is lower. The server's menu opens
  below it.

**Being told**

- On Windows Krew has cards of its own for what comes while you look elsewhere, above the clock: the face, the server, the name,
  where, and up to three lines as they were written, with a small picture. A place has one card, which counts, and no more than three
  stand there. They wait while the mouse is on them.
- A click opens the message. Under the mouse you can answer right there or mark it as read; the keyboard goes back to where it was.
- A private call has a card with buttons to take it or not, and stays until it is over.
- Nothing is put over a game, a film or a presentation, or while you are set to "do not disturb": afterwards one card says how many came.
- The settings say how you are told, whether with the words, in which corner, and whether the taskbar button flashes. A button shows one.
- Threads you are in, answers and mentions in muted places are told of as at Discord, and nobody you ignore is. Notices say what was sent: a
  picture, a sticker, a voice message.
- On Linux a click on the desktop's own notice opens the message, where its `notify-send` knows of clicks.

**Sending**

- Files wait in the box as cards: a small picture, the size, and buttons to cover, name, describe and remove each. Drag one to
  another place, or move it with Left and Right.
- What takes longer shows how far it is, and can be called off; what did not arrive can be sent once more.
- Files held over the window say where they would go, and how large they may be.
- Favourite emoji and GIFs, shared with Discord's own apps. A right click on an emoji or the star on a GIF makes it one; the emoji have
  a group of their own, the GIFs a star beside the search.
- An emoji that is still coming, or that your system's letters do not have, no longer leaves a hole among the others.

**Order**

- Servers and folders can be dragged in the rail; onto another server makes a folder. Whoever may move people drags them from one
  voice channel to another.

**Settings**

- They have pages now: Look, Habits, Notifications, Voice and video, Keys, Streamer mode, About. What you change holds at once.
- Everything can be larger or smaller, from 80 to 200 %: Ctrl +, Ctrl - and Ctrl 0, or under Look. The window stays as large as it
  is, and nothing gets larger than it has room for. While you watch a screen in a call these keys zoom that.
- **Messages close together** puts each on a line with its name and time, without pictures of people.
- Streamer mode hides account names, invitations and what notifications say. It comes on by itself while OBS or Streamlabs runs and
  goes off after it; what you set by hand stays.
- A quiet line over your name says when a new version is out, and leads to its page. GitHub is asked at most once a day and told
  nothing about you; nothing is fetched or started. It can be turned off under About.
- Ctrl+/ shows every key.

**Signing in**

- With the browser: one that leaves at once, because it has an update waiting or because Krew was started as an
  administrator, no longer ends it. It is started again, and then the next browser there is.
- With the phone: when Discord wants a captcha, its page opens by itself, and when it drops the code after that, the page shows
  a new one in the same window.

**Calls**

- Shared screens and cameras can be looked at closer: the wheel zooms to what is under the mouse, up to four times, pulling
  moves the picture, and Ctrl +, Ctrl - and Ctrl 0 do it by keys. A click gives it the stage, two clicks the whole window, Escape
  goes back a step. A finer picture is fetched when there is one.
- The menu of someone in your call has a slider for their voice and one for the screen they show, 0 to 200 %. A double click or the
  small arrow puts it back. **Mute for me** silences them for you alone.
- The arrows beside the microphone and the headphones, or a right click there, choose the device and its loudness. **Try it** shows
  whether the microphone hears you; nothing of that is kept.
- While you read elsewhere the screen or camera you watch stays small in a corner, with mute and leave under it. A click goes back,
  dragging puts it into another corner.
- Sharing your screen starts in Krew: a panel shows your screens and windows as small live pictures, with sharpness, frames
  a second and sound below. Nobody is told anything before you go live. While live the same button changes what is shown
  or stops. On Linux the desktop still asks what to show, once you go live. Sharpness and frames go as far as your account or
  the server's boosts do; the rest is shown dim and says what it needs.
- Windows: calls with camera, screen sharing (with its sound) and end-to-end encryption, the soundboard, voice messages,
  and films and sounds in the window, through `krew-av.exe` beside `krew.exe`. It needs Windows 10 1903 or newer,
  x86-64 and AVX2. It is cross-built on Linux with llvm-mingw and tested by a machine against made-up servers.

**Signing in**

- The code for the phone stands on the first page from the start, beside the way through the browser.
- Discord's page in the browser no longer stays white now and then: it is opened only once a part of it that fails to load is noticed.
- Windows: the browser opens as an ordinary window with its address bar. It is your default browser when that can be steered
  (Chrome, Chromium, Brave, Vivaldi, Edge or Opera), otherwise another that is there, with a sentence saying why. Its private
  profile refuses to sign itself in or to sync, and is removed afterwards, after a crash at the next start. Errors say what
  happened and name the other ways in.

**Also**

- The headings in the list of people count as Discord does, and say nothing where the number is not known.
- Windows: title bar, taskbar and notifications show Krew's own red drop. Closing the window keeps Krew running beside
  the clock: click the icon to bring the window back, right-click it to open the window, mute or unmute, leave a call or quit.
  **Keep running when closed** in the settings turns that off. Starting `krew.exe` again brings the running window to the
  front instead of opening a second one.

## 0.1.0

The first release, for Linux, macOS (Apple's processors) and Windows.

- Servers, channels, threads, forums, private and group conversations, friends, search, reactions, pins, polls, files,
  GIFs, stickers and emoji; making and running servers; slash commands, buttons and forms of bots.
- Chains: one conversation of a busy channel, beside it.
- Linux: calls with camera, screen sharing and end-to-end encryption, films in the window, voice messages. Calls have been
  tried against made-up voice servers, not yet against Discord's own.
- macOS and Windows: no calls or voice messages yet, and films open in the browser. Both have been built and drawn by a machine,
  but not used by anyone yet.
