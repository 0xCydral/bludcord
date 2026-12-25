# Changes

What people who use Krew will notice, newest first.

## Unreleased

- **Discord's own `/tts`.** `/tts` and some words send a message that is read aloud to everyone who has the channel open, in a call or not. It
  stands first in the list one gets by typing `/`, where the server allows it, and in private chats. What others and you send that way is read by
  this computer's own voice, in Spanish or English as the words are where such a voice is installed, as loud as you hear others in calls and on the
  same output. A small speaker stands beside the message while it is read, and a click on it ends that. **Read /tts messages aloud** under
  Notifications says where: in the channel you look at, in every channel, or never. Nothing is read from what you muted, from people you muted,
  ignore or blocked, on Do not disturb, while you are deaf, or in streamer mode while it hides notifications.
- When your settings, your drafts or the last messages cannot be saved, because the disk is full or the folder is locked, one line says so, and
  Krew tries again every 30 seconds until it works. Before, they were lost without a word.
- When the program for sound and films ends right at its start, Krew tries it again up to three times, and the call or film one asked for goes
  on by itself. Before, one such start was enough to be without sound until the next start of Krew.
- When that program ends in the middle of a call, nothing of it stays behind: a share, the ringing and an unfinished voice message end with it.
- Moving stickers made of thousands of frames no longer hold Krew up, and the drop that waits for Discord hops slowly while you are in another window.

## 0.5.2

- **The search is there in forums too**, behind the magnifier in the head of the page or with Ctrl+Shift+F. Ctrl+F goes to the search over the posts.
- One click changes between the whole server and the open channel, forum or post. A private chat is searched for itself, and says so.
- Filters are chips: a click lets go of one, and the search is asked anew at once. Each message found says where it is from, a post with its
  forum. What was found stays beside the page while you go from one to the next.
- Ctrl+K finds posts and threads by any words of their title, old ones through Discord, people of the open server, and every line of the settings: type
  "noise" and Enter shows the switch.
- While Discord is still sorting a server the search says so and asks again by itself. What it refuses is one sentence with a way to try again.
- Several marks of a forum at once are asked for the way Discord's own page does, so that all of their posts come.

## 0.5.1

- **Forums can be searched.** Over the posts stand a search, the forum's marks and the order, last active or newest. Titles that are there are
  found while you type, by any of their words and without accents; Discord looks through the rest, old posts too, and more come as you scroll.
  Marks and order are remembered for each forum. Ctrl+F goes to the search, the arrows from post to post, Enter opens, Escape empties it.
- A post shows its marks, how much was written, whether something is new, when it was last active, its first picture, and whether it is pinned or
  locked. In a wide window two or three stand side by side. The way back from a post leads to where you were.
- In the list of channels at most five of the posts you follow stand under a forum, the last ones written in, with **Show N more** for the others.
- **New post** opens a form with title, text, marks and files. It stays until Discord has the post, so a refusal loses nothing.
- **The small picture of a call stays where you put it.** It can stand anywhere in the window, and is pulled larger or smaller at its corners. Krew
  remembers both. A double click on one of its corners puts it back.
- Krew has an icon of its own: a glass speech bubble, half full of blood.
- And the blood in it moves. On the page for signing in, while everything is fetched, on the page About and at the top of the servers it
  sways when the mouse comes near or a message for you arrives, as liquid does, and comes to rest again. With **Calm** it lies still.
- Leaving a channel while the drops under **New** were still coming no longer keeps the window drawing 60 times a second.
- The soundboard's shelf: its slider says **How loud**, the sounds stand under their server's name and under "From Discord", and those at
  hand above them. A star on each sound keeps it at hand with a click. A sound lights up while somebody plays it, sounds with a picture of
  the server's own show it, and the shelf is only as high as its sounds need.
- Resting the mouse on the button of the soundboard shows who played the last three, with their faces. What was played comes and goes softly
  on their place, with a sign when it was silent for you.

## 0.5.0

- **Watching a stream costs less.** A 1440p stream at 60 frames took about 20 ms of the window's time for each picture and now takes one or
  two, so the program stays quick and a game beside it keeps more of its frames.
- **Streams stay sharp when they are shown large.** A 720p stream over a 1440p screen keeps its edges and its small text instead of going soft.
- **Older messages say what people are called in the server**, and show their colour there. Before, that was so only for whoever had
  written while Krew ran or stood in the list at the right.
- **Channels and categories can be dragged into order**, in servers where you may change them: among others, into another category
  or out of all. A channel keeps its own rights, unless you say that it should take over those of its new category. Whoever may
  change channels also sees empty categories. Escape, or letting go beside the list, leaves everything as it was.
- Who wrote to you in private, or in a group, stands with their face above the servers until you have read it.
- The card of a person opens beside the face or name you clicked, no longer always at the same height; one's own opens above one's
  own line.
- **Copy link** in a message's menu copies the link in the message, the one under the mouse if there are several. The link to the
  message itself is now **Copy message link**.
- The preview of a link that is hidden as a spoiler is hidden with it.
- Channels that take a role no longer go missing after Krew has connected again.
- When Discord refuses a new order of servers, or a favourite, it goes back to how it was, and one line says why.
- What you drag scrolls its list on by itself while you hold it at an end.
- On Linux the desktop no longer refuses to share the screen with "The desktop has no way to share the screen". Closing its question
  without choosing anything does not say so either, and stopping while it is open holds nothing up.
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
- **Every sign says what it does** when the mouse rests on it: those on a message, beside a friend, in the box for writing and the
  crosses that close something. The label stands beside its sign and no longer covers it.
- The mouse on the time of a message shows its day and date.
- A name that is cut in the list of channels, among your conversations or beside the messages is shown whole under the mouse, as is
  that of the server.
- A right click on the server's name opens its menu, as a click does.
- **People**, wherever you meet them, have one menu: profile, note, what is in common, adding or removing them as a friend, blocking,
  and the name of their account to copy. The menu of a private chat has it too; before, it could only mark as read, mute and close.
- **Call a friend what you like** ("What you call them"). The name stands in private chats and in the list of friends, and only you see it.
- Removing a friend and blocking someone ask first.
- The field on the page of friends finds a friend by any of their names, also those who are away, and Enter opens the chat with them. The
  tabs say how many people they have.
- The card of a person says since when they are on Discord and in this server, and a click on the name of their account copies it.
- A menu that is higher than a small window puts what does not fit behind "More".
- **Private chats in which something waits stand above the servers**, with who writes and how much, until they are read.
- What a channel is about opens whole with a click, with its lines and links; it is in the menu of the channel too.
- A right click on the sign at the top left marks everything as read, in all servers and private chats. Shift+Esc does it for the open server.
- The menu of a server can leave its muted channels out of the list; one that calls you is there all the same. That of a category folds
  every category or opens them, and marks what is in it as read.
- What is muted says until when. In the menu of a channel "Delete" stands at the end, away from what one uses every day.
- A voice channel with room for only so many says how full it is.
- Ctrl+Alt+Up and Ctrl+Alt+Down go from server to server, and Ctrl+P opens what is pinned. The keys for the next channel and for a page
  up or down work where there is no box to write in too.
- A picture that is looked at has buttons to save it, to copy it and to open it in the browser, and stays open meanwhile.
- The list of channels of each server comes up where you left it. A channel out of sight that calls you is told of at the edge of the list, and
  a click goes there.
- Signing out asks first.
- **A small picture of a shared screen before you watch it**: in its place in the call, on the card of whoever shows it, and beside
  them in the list of channels while the mouse rests there. Discord renews it about once a minute; it is fetched only while you see its
  place, and starts no stream.
- **Words that are spelled wrong get a fine line** on Windows, by its own checker, in the languages it is set up for and always in Spanish and
  English at once: a word is wrong only when none of them knows it. Names, links, code, commands and laughter are left alone. A right click has
  what may have been meant, "Add to dictionary" and "Ignore". A switch is under Habits; nothing you write leaves the computer for it.
- A right click in the box for writing cuts, copies and pastes.
- **Dates and hours are written as Windows is set to**: which comes first, the signs between, and 12 or 24 hours.
- Shift+Up in an empty box replies to the last message, and once more to the one above it.
- **Back to everyone** shrinks to an arrow when the mouse rests, so that it hides little of the picture.
- In a narrow window the head of a page keeps the channel's name for as long as it can: what the channel is about goes first, then the
  search gets narrower, and the signs move closer together.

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
