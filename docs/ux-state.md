# What ux-state leaves for the page

Everything here is in `apps/krew`: state and requests only, no drawing. Tests are in
`state/ux_tests.blood`; the made-up Discord and `tools/end_to_end.py` cover clicks, inbox, where one
left off, uploads and favourites.

## 1. A click on a voice channel

- `Msg.Open { id }` now calls `App.click_channel(id)`. A guild `Voice` or `Stage` channel opens its
  page and: joins when not in a call, changes over when in another, and only opens when already in
  it. Without `CONNECT`, in a full call (unless `MOVE_OTHERS`), for a bot or with no helper, it
  opens and `a.fail`s the reason (toast). A `Stage` is joined as a listener (voice state update 4
  has `self_mute:true`; `Call.listening`). DMs and group calls stay on their button.
- `App.why_not_join(channel) -> str` is the pure check. Keyboard walking (`step_channel`), the quick
  switcher (`take_lead`), starting where one left and plain `App.enter` never join.
- Cost: the click opens the page as before (its usual page load) plus one gateway op 4; a refused
  click sends nothing.
- `pkg/ui`: `Button` gained `Back` and `Forward`; Windows `WM_XBUTTON*`, Wayland `BTN_SIDE`/
  `BTN_EXTRA`/`BTN_BACK`/`BTN_FORWARD` and X11 buttons 8/9 map to them (wire bits 3 and 4).

## 2. Inbox

- State: `a.store.inbox` (`Inbox`: `mentions: Vec<Message>` newest first, `more`, `loaded`, `busy`,
  `before`, `on`, `tab` 0 mentions/1 unreads, `looking`, `previews: Map<u64, Vec<Message>>` oldest
  first, `preview_busy`). Messages from the gateway with a server ping join `mentions` at once
  (`Store.said` -> `Store.inbox_hear`); deleted ones leave (`Unsaid`).
- Messages for the page: `Msg.Inbox(InboxDo)` with `Open`, `Mentions`, `Unreads`, `More`, `Close`,
  `Dismiss(id)`, `Goto(id)`, `Look(channel)`, `ReadOne(channel)`, `ReadGuild(guild)`, `ReadAll`.
- Calls: `App.inbox_unreads() -> Vec<u64>` (newest first, muted channels and muted servers left out,
  no request); `App.inbox_preview(channel) -> Vec<Message>`; `App.inbox_look(channel)` asks for its
  last 10 messages only then; `App.inbox_mentions(older)`; `App.dismiss_mention(id)`;
  `App.goto_mention(id) -> bool` (opens the channel and jumps, loading around it when needed);
  `App.read_channels(ids)` and `App.ack_bulk(targets: Vec<(channel, message)>)`.
- Cost: `Open`/`Mentions` GET `/users/@me/mentions?limit=25&roles=true&everyone=true` (plus
  `&before=<oldest>` for `More`); `Look` GET `/channels/{id}/messages?limit=10` once per channel;
  `Dismiss` DELETE `/users/@me/mentions/{id}`; each read marks local state at once and POSTs
  `/read-states/ack-bulk` with at most 100 `read_states` per call (`read_state_type:0`). A bot
  account asks for nothing and shows no unreads.

## 3. Where you left off

- `App.left_off() -> Option<LeftOff>` for the open channel, as fixed when it was opened:
  `channel`, `from` (last read id, same as `a.mark`), `first` (first unread id, 0 while unknown),
  `count`, `more` (not all unread are loaded: show `50+`), `since` (ms of the first unread),
  `waiting`. `LeftOff.title(l)` gives `"3 new messages"` / `"50+ new messages"`;
  `App.left_off_title()` is the same for the open channel (empty when none).
- As in Discord a channel opens at its newest message and is read with that. `Msg.JumpUnread` / `App.jump_left_off()` goes to `first` (loads around it when
  not loaded; when it is not known yet, as soon as it is). `Msg.JumpNewest` /
  `Msg.Bottom` / `App.jump_newest() -> u64` goes to the bottom, marks read and returns how many came
  meanwhile; `App.came_meanwhile() -> u64` is that count for a bar while the list is above the
  bottom. `Msg.MarkRead` / `App.mark_here_read()` marks the open channel read to its newest message
  even when not loaded. Escape with nothing else open calls `jump_newest`. The bar stays where it
  was (`a.mark` and `a.left` are kept) until another channel is opened.
- Cost: opening an unread channel uses its usual latest page; when the unread stretch is older than
  what loaded, one GET `?after=<from>&limit=50` (and `?around=<first>&limit=50` when the list has to
  show it). Reading sends the usual ack POST. No request while nobody looks; the window wakes once a
  second only for slow mode.

## 4. Back and forward

- `a.trail: Trail` holds `places: Vec<Place { guild, channel }>` (max 50, no doubles in a row, the
  forward part dropped on a new place) and `at`. `App.remember(guild, channel)` is called by
  `App.enter`; `App.trim_trail()` drops places whose guild/channel is gone (also on
  `ChannelLost`/`GuildLost`). `Place { guild: 0, channel: 0 }` is friends; a server page is
  `channel: 0`.
- `Msg.Back`, `Msg.Forward`, `App.back() -> bool`, `App.forward() -> bool`,
  `App.history(by: i64)`. Keys: Alt+Left/Right (Cmd+[ and ] on macOS) are handled in
  `App.global_key` while the box has the keyboard. Mouse `Button.Back`/`Button.Forward` are handled
  in `App.log_input` (message list) and `App.box_input` (writing box). Other surfaces should turn
  their `Down { button: .Back | .Forward }` into `Msg.Back`/`Msg.Forward` (page owner's wiring).
- Cost: no request, no new state kept; scroll positions stay the per-pane `slides` as before.

## 5. Slow mode

- `Store.slow_seconds(channel)` returns `Channel.slow` unless the account is a bot or has
  `BYPASS_SLOWMODE` (1 << 52). Present Discord docs (read 2026-12-23) no longer exempt
  `MANAGE_MESSAGES`/`MANAGE_CHANNELS`; that changed on 23 February 2026. The check is in
  `state/slow.blood`. If the old rule is ever wanted, change that one expression.
- `App.slow_left(channel) -> u64` whole seconds left; `App.slow_text(channel) -> str`;
  `App.slow_note(channel)` starts the wait after one's own message (`App.post`, forum posts, voice
  messages); `App.slow_refused(channel, seconds)` starts it from a server refusal's `retry_after`.
  A refused send (`Reply.Slow`, HTTP 429 code 20016 from `rest.blood`'s `slow_wait_body`) marks the
  message failed and does not retry in the worker.
- `App.send` and `App.send_beside` call `App.slow_hold(channel)`: while time is left the text, files
  and draft stay in the box, no job is made and a toast says `Slow mode: write again in Ns`.
- `App.slow_shown()` is true only while the window is visible, focused and the open channel is
  waiting; `App.beat()` returns `1_000_000_000` ns then and `10_000_000_000` when idle.
- Cost: no extra requests while held; the only wake-up is one per second while looking at that
  channel.

## 6. Uploads

- In the box: `a.file_meta: Map<str, FileMeta { name, about }>` and `a.veils` (spoiler) keyed by
  path, order is `a.files`. `Msg.Upload(UploadDo)` with `Cancel(id)`, `Retry(id)`,
  `Name { n, name }`, `About { n, text }`, `Spoiler(n)`, `Move { from, to }`. Calls:
  `App.set_file_name`, `App.set_file_about` (clipped to 1024 letters), `App.toggle_spoiler`,
  `App.move_file`, `App.sent_file_name(path, veils)` (`SPOILER_` before a renamed/covered name),
  `App.attachments_json(files, veils)` (adds `description`), `App.files_too_big(channel) ->
  Option<str>`, `App.upload_limit(channel)`.
- Limits: account 10 MB free, 50 MB Basic/Classic, 500 MB Nitro; server boost level 2 lends 50 MB and
  level 3 lends 100 MB; the larger applies in a server, account only in private. `send` refuses the
  whole message before any job when a file is over, with the file's size and the limit in the
  toast. Sizes are noted by `App.note_sizes(paths)` from `run.blood` when files arrive.
- On its way: `a.uploads: Map<u64, Upload>` keyed by the message's nonce id. `Upload { id, channel,
  files: Vec<UpFile { path, name, size, sent, spoiler, state }>, total, sent, state, why }` with
  states `Waiting`, `Sending`, `Done`, `Failed`, `Cancelled`. `Upload.fraction()` and
  `UpFile.fraction()` are 0..1; `App.upload_of(id) -> Option<Upload>`. `rest.blood` sends
  `News.Upload { id, file, bytes }` as each file's bytes go into the request body, and the message
  body carries the chosen names/descriptions/order.
- `App.cancel_upload(id) -> bool` marks a waiting/sending upload `Cancelled`, puts every file not
  yet `Done` back into `a.files` (with its spoiler), removes the pending note, and wishes
  `.CancelUpload(id)` so the worker skips it; if Discord already got the message, `Reply.Sent` sees
  the cancellation and asks to delete it instead of showing it. `App.retry_upload(id) -> bool` (open
  channel, state `Failed`) sends the same files again once through `Retry` and removes the old
  entry; `Reply.Failed`/`Reply.Slow` keep `why`. Nothing is sent twice.
- Cost: one multipart POST as before; progress news per file (no extra HTTP); cancel may send one
  DELETE if Discord already answered.
- Drafts: `a.drafts` holds what was being written in each channel (`Draft { text, stands, files,
  veils, file_meta, reply_to, reply_ping }`); `App.enter` keeps the open channel's and takes the
  next one's, files included. Files brought back that are gone are left out by
  `App.check_draft_files` (the `.CheckFiles` wish) with one toast. `App.all_drafts` is the open
  channel's draft from the box and those put away; `App.drafts_json` / `App.recall_drafts` keep
  them in `drafts.json` beside `past.json`, under the same account key and `keeps_past()` rule,
  written at most every 3 s when changed and at the end; signing out or `NoPast` removes the file.
- Sends not yet arrived: `a.unsent` goes into the same `drafts.json` under `unsent`, with
  `.Failed("The program ended before it was sent")` for what was still `.Sending`;
  `App.recall_drafts` puts them back into the store as failed and into `a.unsent`. Retry
  (`Act.Retry`) sends with the same id/nonce through `App.post_as`, `App.post_sticker_as` and
  `App.post_voice_as`. A history page carrying that nonce drops the failed note by itself
  (`Store.fill` and `App.nonces_arrived`). At Quit the window closes first; `show()` waits up to
  2 s while `App.waiting_text()` (plain text, no files, sticker or voice, `.Sending`) holds,
  takes `.Reply` news meanwhile, then saves prefs, past and drafts.

## 7. Favourites

- Proto 2 (`FrecencyUserSettings`: `favorite_gifs` = 2, `favorite_emojis` = 5; numbers in
  `discord/settings_proto.blood` with the discord-protos/userdoccers source) is read once after
  sign-in (`Fresh -> App.load_favorites`, non-bots only) and kept as `a.store.proto2` (base64) and
  `a.store.favorites: Favorites { emojis: Vec<str>, gifs: Vec<FavGif> }`.
- `Msg.Fav(FavDo)` with `Load`, `Emoji { id, on }`, `Gif { gif, on }`, `ToggleEmoji(id)`,
  `ToggleGif(gif)`. `App.fav_set_emoji(id, on)` and `App.fav_set_gif(gif, on)` change the local list
  at once and send only the changed field (`patch_emoji_text` / `patch_gifs_text`), copying every
  other top-level field and unknown bytes as they came. The PATCH body carries
  `required_data_version` from the proto's `versions.data_version`. On `out_of_date` the reply is
  followed by one GET and one more PATCH; a second refusal keeps Discord's list, clears the change
  and says so. `App.proto_got`/`App.proto_saved` handle the replies.
- Cost: one GET at sign-in (and one more only when Discord says the proto changed meanwhile), one
  PATCH per change (batched while one is on its way).

## 8. Order

- `App.set_folders(all: Vec<Folder>)` still updates the rail at once (`store.sort_rail`) and now
  reads proto 1 first when it is not known (`GET /users/@me/settings-proto/1`), merges only
  `guild_folders` (`folders_field` keeps `guild_positions`, unknown fields and the bytes of folders
  that did not change), and PATCHes with `required_data_version`. `out_of_date` is read anew and
  tried once more; two in a row restore the rail from the last proto and say so. `Folders` from the
  gateway clears the cached proto. `Deed.Shift` and the folder form call it as before; bots change
  only the rail.
- Moving someone into another call: `App.can_move_to(user, channel) -> bool` (same server, target is
  voice/stage with `CONNECT`, user is in another call, `MOVE_OTHERS` in both calls, not self, not a
  bot) and `App.move_to_call(user, channel) -> bool` (checks, says why on refusal; on success PATCHes
  `/guilds/{guild}/members/{user}` with `{"channel_id":"..."}` and says "Moved to …").
  `Msg.MovePerson { user, channel }`; the "Move to another call" shelf now lists only calls
  `can_move_to` allows. Cost: one PATCH.

## 9. The page's own state

- Settings: `Over.Settings` shows `a.page: Leaf` (`over/pages.blood`). A page is a `Form` with the duty `.Set(page)`; what is
  changed holds at once through `App.settle(n)`, by the entry's `key`. A new setting is one entry in `App.page_form` and one
  line in `settle`. `App.forming()` is true for forms and settings alike. From `BROAD` on the entries from `form.halve` on stand
  in a second column (`entry_x`); it begins at the heading that makes both about as tall, or between two entries where there is no
  heading. `field_w()` is the width of a column, `span_w()` that of both.
- Letters: 12, 13, 14, 15 and 17 points and the titles. No halves.
- Tracks: `Dial` says what is pulled, `App.gauge(d)` where it stands, `Msg.Dial { what, to, held }` and `Msg.DialUp` move it
  (`look/dial.blood`). While `held` nothing is written; the last value is kept when the mouse lets go.
- `Ears.hushed`: whose voice is silent here. `App.hush_voice(user, on)` tells the helper 0 and keeps the loudness beside it.
- `a.mic_test`: the file of a `record` that only serves the level meter. `App.arrange_mic` ends it (`recorded` with `keep` false,
  and the file is removed) as soon as nobody sees the meter or the window is left.
- `a.corner` and `Prefs.corner`: the call in a corner while another page is open (`pages/corner.blood`). `App.corner_film()` is
  what it shows; its picture is the only one the helper is asked for then.
- The thumb buttons and Alt+Left/Right send `Msg.Back`/`Msg.Forward` from everywhere: `draw` hears what nothing else took.
  Over an open panel `Back` closes that.

- Bars: `App.new_bar()` is what the bar over new messages shows; `a.left_done` puts it away once the first of them was in sight or
  all was marked as read. `App.foot_bar()` tells when the one at the foot stands (`pages/bars.blood`).
- `Over.Inbox` shows `a.store.inbox`; `App.letters()` is its list, line by line (`over/inbox.blood`).
- `App.banner_h()` is how high what stands above the list is: 124 with a server's banner, 84 in a window lower than 780, 52 in one
  lower than 620 and without a banner, 0 in Teams.

- Files: `App.files_room()` is what cards and lines for uploads take above the text; `App.going()` are the uploads with a line, after
  0.7 s or when they failed; `a.cards_at` is the first card shown (`pages/files.blood`). `Duty.File { n }` is the form of one.
- Dragging inside the window: `a.carry: Option<Carry>` and `Msg.Carry(CarryDo)` (`pages/carry.blood`). `App.carry_hear` turns the
  mouse into it; without a pull `Drop` is the click it would have been. `rearranged` is the pure order of the rail.
- `a.only_stars` shows only the favourite GIFs; `App.star_emoji`, `App.star_gifs` list them (`over/stars.blood`).
- Surfaces: ground, corner, edge and shadow come from `look/surface.blood`. A page says what something is made of (`Make`): `s.make(m)`
  is the style, `coat(v, s, m, w, h)` the light on it, first in the group; `slab` and `press` do both. `glass` is the lit edge over a
  picture. Pages do not write their own. The page stands `App.lip()` from the edges and is `App.page_h()` high, what is beside the messages
  at `App.beside_x()`, `beside_w()` wide.
- What is wet is painted once for each look and scale: `a.wets` (the button that hangs up, beads, the light around who speaks, the way
  home; `blood/wet.blood`) and `a.vein` (the pool under the open channel). `a.glow` is the light of the stream on the wall of a call,
  taken from its picture at most every half second, not with Calm (`App.glow_due`, `take_glow` in `pages/wall.blood`).

## 10. Size, streamer mode, a new version

- Size (`look/size.blood`): `Prefs.size` is what was asked for, `App.size_now()` what the window has room for (at least 620x400 points
  stay). `App.resize(by)` goes a step, `Msg.Resize(1 | -1 | 0)`. The runner gives it to the window (`set_ui_scale`); `a.w` and `a.h` are
  points after that, `a.out_w` and `a.out_h` before. `App.lens_ready()` has the keys first.
- `Prefs.tight`: `App.tight()` tells where it holds, `Scene.tight` and `in_by` carry it into laying messages out.
- Streamer mode (`state/streamer.blood`): `Prefs.stream` is whether it is on, `stream_self` whether it came on by itself, `stream_auto`
  whether it may; `hide_names`, `hide_codes`, `hide_told` what it hides. Whatever shows the name of an account asks `App.account(name)`,
  an invitation asks `App.hides_codes()`, a notification goes through `App.told_plainly`. Chore `.Films` looks at the names of what runs
  (`errands/running.blood`), and only while `App.film_due()`.
- A new version (`state/newer.blood`): `App.newer_due()` once in 24 hours, chore `.Newest` asks, `App.newer_word()` is what is told until
  `Msg.PutNewer`. `App.newer_h()` is the room it takes from the list.

## 13. Discord's own /tts

- `Prefs.tts`: 0 "In the channel I look at", 1 "In every channel", 2 "Never"; one entry on the page Notifications. `App.voice` says whether
  this computer has a voice, else the entry's hint says so. `App.tts_offered()` asks for the right `SEND_TTS`; `App.tts_command(text)` is
  true for `/tts` and its words in the main box, without files, and `App.send` then sends the words with `tts`. While it is, the box
  shows `/tts` in the colour of links and, before the first word, what is to follow.
- Hearing: only a message that just came (`Effect.Heard`, one's own as `Effect.Echoed`) is offered to `App.speech_hear`. `App.may_speak(channel,
  who)` has all the reasons not to, and is asked again before each and, in `App.speech_check`, while one is read. `App.speech` has `now` and
  at most five in `queue`. `Wish.Speak(SpeakJob)` starts one, `News.Spoken(id)` ends it, `Wish.SpeechStop(turn)` ends that turn and all before.
- On the page: `Scene.reading` is the message being read, and part of what a laid out message is remembered by (`Laid.read`). Its speaker
  stands in the gap left of the words, so nothing moves; where there is no gap (bubbles, tight, beside a call) the words make room.
- The voice is in `pkg/desk` (`speech.blood`, `win.c`, `posix.c`), on the thread of `speech_worker`. In a test (`KREW_AV_TEST`,
  `KREW_TEST_SERVER`, `KREW_TEST_SPEECH`) nothing is heard: the words go into the file `KREW_TEST_SPEECH` names, for as long as
  `KREW_TEST_SPEECH_HOLD` says in milliseconds.

- Saving: `OnDisk` in `errands/keep.blood` remembers for the settings, the drafts and the last messages what is on the disk, and waits
  `KEEP_EVERY` (30 s) after a write that failed. Each says so once until it works again; drafts and last messages share the sentence.

## Languages

- The English text is the key; its Spanish stands in `apps/krew/words/es.txt`, of which `tools/words.py --write` makes `words/table.blood`. `tools/words.py`
  fails when a text has no Spanish, when the values in both differ, or when a text is shown past the table; its list of exceptions has a reason for each.
- A text is made with `a.t("…")`, with values `a.tv("In {server}", [("server", name)])`, counted `a.tn(n, "{n} post", "{n} posts")`, and `a.tc("thread", "Put
  away")` where one English word is two in Spanish. An `App`, a `Skin`, a `Store`, a `Scene` and a `Local` know the language; others are given a `Lang`.
- Tasks and the helper know none: they write English down (`~` in `es.txt` when it has values in it), and `a.heard(why)` says it where it is shown. `App.say` does that by itself.
- `App.speak()` runs in every turn of the loop: `Prefs.lang` (0 Discord, 1 English, 2 Spanish), then `Store.locale` (the account's), then what the system speaks. When
  that changes, all that is kept laid out is made anew. `KREW_LANG=es-MX` stands for the system's language. What Discord is told of it (`discord/guise.blood`) has nothing to do with this.
- In a script: `do tongue 0|1|2`, `do page N`, and `texts` writes what stands in the open form, page, menu, shelf or question.

## Trying it by script

`do try filming` and `do try newer` show streamer mode and the word about a version in the made-up account. In a test
`KREW_TEST_PROGRAMS` names a file with the programs that are to run, one a line; without it none does.


`tools/end_to_end.py` uses `do …` script lines (`state/script.blood`) to reach what has no button
yet: `do inbox mentions|unreads|look N|goto N|dismiss N|readall`, `do fav emoji ID`, `do fav gif
URL`, `do upload name|about|veil|move …`, `do back|forward`, `do left jump|newest|read`. Keys
`alt+left`/`alt+right` and `key esc` exercise the trail and the unread bar without a special door.

## 11. The cards that tell of what came

- Who is told of what: `Store.tells(m, ping)` in `state/told.blood`, with its table of cases in `told_tests.blood`; the words are
  `told_words(store, m)`. Sound, flash, count and cards go by the same answer.
- Their life: `a.cards` (`state/cards.blood`). `App.tell` puts one there, `App.cards_turn` takes time off and lets go, `App.cards_beat`
  says when to look again (none while there is nothing), `App.card_do(CardDo)` is all a user does (`Msg.Told`).
- `a.cards.here` says whether this system has them: Windows alone. Elsewhere `App.telling()` is `.System` and `Wish.Notify` goes to the
  desktop; on Linux `note_worker` waits for a click on it.
- How they are laid and look: `over/notices.blood`. `App.lay_cards` sets the words and says where each goes; `cards_turn` glides them there.
- Their window (`Where.Cards` in `run.blood`) is made with the first card and closed with the last, and all its pictures with it. It is as
  high as three cards; `desk.slip_cut` leaves only the part with cards to the mouse. Its timer is its own, so the page is not drawn for it.
- `desk.screen_busy()` is asked at most once a second, and only when something is told, stands there or was missed. Windows does not tell
  programs of its "do not disturb": no official way was found, only that a focus session runs, which is another thing.
- With `KREW_TEST_SERVER` they stand off the screen, unless `KREW_TEST_CARDS` is set.
- In a script: `do try cards` as if this system had them and the window were behind another, `do tell private|long|called|picture|many|rich|
  emoji|wide|right|bare|call`, `do try clear`, `do around game` and `do around`, `do look N`, `do size N`, `do calm`; `near LINE` does a line in
  the window of the cards; `blur` and `focus` say whether somebody looks at the window (`near shot F`, `near move X Y`, `near click X Y`, `near focus`, `near type …`, `near key enter`).

## 12. The messages of a call

- `pages/beside.blood`. One rule: they are there until one closes them. `App.chat_at()` says where: `.Below` a small call, `.Beside` a large one
  (`a.stage_big`, also while one stream has the stage), `.Shut`, or `.Over` the page where stage and messages do not both fit
  (560 and 340 points). `a.prefs.chat_shut` holds the channels in which they are closed, `a.prefs.chat_w` their width.
- `App.chat_x()` is how far from the page's left end the messages begin, and `App.log_x()` the same in the window: whatever counts from the
  messages' left edge starts there, not at `main_x()`. `App.stage_w()` is the call's width, `a.log_w` that of the messages.
- `App.arrange_chat` goes from one arrangement to the next in 240 ms by the clock. Meanwhile `arrange_looks` asks the helper for nothing, so
  the picture that is there goes along; once there it asks for the size it has.
- While they are closed nothing is marked as read: `read_here` and `.Heard` ask `App.chat_shown()`. `App.chat_news()` counts for the sign,
  `a.chat.pass` is what passes for five seconds.
- What passes stands above the names it would cover (`App.pass_foot`). The way back to everybody is in words for 4 s after the stream took the
  stage and after the mouse moved over it, while the mouse is on it, and while it has the keyboard; else it is an arrow of 34 points.
  `App.words_turn` is asked in every turn of the loop, `App.words_beat` says when it wants the next.
- The head of a page gives way in the order of `head_room`: the topic, the search, the distance of the signs, the size of the name.
- What is opened beside a large call (search, pins, people, a chain) stands in the place of the messages; their sign leads back.
- Messages: `Msg.Chat(ChatDo)`. In a script: `pick Back to everyone`, `pick What passes`, `pick The edge`; in the demo `do tell there`,
  `do tell crowd`. `tools/calls.py EXE FOLDER beside` tries it with a real stream.

## 13. Forums

- `a.forum` (`state/forum.blood`) is the forum that was opened last and stays while one of its posts is read: search, place and marked post
  are there on the way back. `App.arrange_forum` works out the bar (`forum.lay`) and the posts in order (`forum.list`) before each picture;
  drawing (`draw_forum` in `pages/panels.blood`) and `App.forum_spot` only read them. All a user does is `Msg.Forum(ForumDo)`.
- `forum.posts` is all that is known of it, `forum.found` what Discord found for the present question. A post is shown when its title holds every word
  that is looked for (`forum_fits`) or Discord found it, and it has one of the marks chosen. `Post.at` is what it is ordered by: it is taken when Discord
  answers or the forum is opened, so that nothing moves away while one looks.
- Requests: `GET /channels/{id}/threads/search` with 25 at a time, 300 ms after typing, at once for marks and order, and for the next stretch 300 points before the
  end of the list. Several marks go in one word with commas (`tag=1,2`), as Discord's page sends them. No `archived` in it: `true` would be the old ones alone, `false` the open ones. Each question has a number (`turn`); answers to older ones are dropped.
- Discord sorts a server at the first search and answers 202: `Reply.Later` sets `forum.due`, and it is asked again by itself, eight times at most. What it refuses is one
  sentence on the page (`forum.why`), never a toast.
- How many messages of a post are new is known only when its messages are here (`App.post_new`); else it says "New".
- A forum has no box for writing. The wish `.FocusBox` goes to the search there (`take_focus`). What an earlier version kept as its draft is put into the form for a new post (`App.take_begun`).
- `Store.lines` shows at most `POSTS_UNDER` followed posts under a forum, the last ones written in and always the open one; `a.unrolled` holds the forums with all.
- In a script: `seen` writes what a forum and the list of channels show as JSON; `pick` knows posts, marks, "Last active", "Newest", "New post", "Empty the search",
  "Show all posts", "Try again" and "Show all followed".

## 14. The search

- `over/find.blood`. `a.find` is what is written, `a.find_set` the filters that hold (each as it is written, `from:ana`), `a.find_here` whether only the open channel is
  searched. `App.gather_filters` turns a finished filter into a chip; `App.filter_asks` is what one asks of Discord, or what is wrong with it.
- Whatever changes the question after something was searched for (`a.find_asked`) asks anew at once: a filter dropped or taken, the other place.
- `a.find_turn` numbers the questions. 202 is `Reply.Later` (`App.find_later`, asked again by itself eight times at most); a refusal is `a.find_why` in the panel, never a toast.
- Threads that come with an answer are kept in the store, so that `App.found_in` can say "forum › post".
- `App.enter` leaves the panel open when the channel is of the same server and the whole server was searched. In a forum `panel_now` knows only this one panel;
  `a.forum.field` says which of the two fields the keyboard is meant for.
- Ctrl+K (`gather_leads`): threads need a part of their name or all words in any order; people of the open server and lines of the settings (`Quest.Page`) stand below
  channels and friends. 400 ms after typing at most four forums of the open server are asked for titles (`Tag.Titles`); what fails there says nothing.
- In a script: `found` writes what the search and the list of Ctrl+K show as JSON; `pick` knows chips by their words, "In the server", "In this channel", "First found",
  "Look in the whole server", "Try the search again" and, in a forum, "Search messages".

## 15. Every day

- `App.faces` are the private chats that wait, above the servers (`pages/faces.blood`); `rail_first()` counts them in. `without_muted` thins the list of a server
  (`Prefs.thin`), `side_calls()` is how far a call out of sight is, `turn_side` keeps where each list stood.
- `bond_items(user)` is what one can do about a person wherever they are met; what cannot be undone goes through `sure`. `Store.pals` are the user's own
  names for friends, and `name_in(0, user)` answers with them.
- `App.menu` folds a menu that is higher than the window (`folded_menu`).
- `Over.About` shows a channel's topic, laid by `arrange_about`.
- A label over a button is drawn outside of the button's group: nothing can be put above the top of its own (`box_tips`, `draw_bar`).
- Pictures of shared screens: `talk/peeps.blood`. `peeps_seen()` says whose is in sight, `arrange_peeps` asks at most once a minute. Their addresses end
  in `#peep` and a number, which the fetcher takes off; they are never written to the disk.
- Dates: whatever writes one takes a `Local` (`App.local()`, `Scene.local()`): the zone and `Dates`, read from Windows when the window comes to the front.
- Spelling: `text/spelling.blood` says what is a word, `state/spell.blood` when to ask and what to do, `errands/speller.blood` asks on a task of its
  own. In a test `KREW_TEST_WORDS` names a file with lines `wrogn=wrong,grown`, and `KREW_TEST_FORMATS` is like `M/d/yyyy|h:mm tt`; without them a
  test has no checker and dates as `24.12.2026 19:55`.

## 16. The program's own sign

- `blood/sign.blood` paints the glass bubble of `tools/icon.py`, in the same units (1024 for the whole icon): small at the top of the rail, large on
  the page for signing in, while everything is fetched and on the page About. `Cut` is what does not move, worked out once for each size;
  `Cut.paint` lays the blood in between. Light looks have it on the icon's dark plate.
- `Slosh` is the liquid: four standing waves, each with its own time and loss, for the surface in front and for the one behind, which goes the other way.
  They add to the wave the icon has, so that at rest it is the icon. `Slosh.push(high, from)` stirs it: the mouse beside it, a message (`App.stir_sign`).
- `blood/sign_small.blood` paints the same for the icon beside the clock and the taskbar button, as `small()` in `tools/icon.py` draws it: for 2 s after a
  message that is told (`App.tell`), and while `a.ringing` is not empty. `App.tray_step` says when a picture is due (88 ms apart) and when the program's
  own icon has to stand there again; `desk.icon_show` puts them there, with the red dot. Asked of Windows only while it wants to move: `desk.animates`
  and `desk.screen_busy`.
- `App.sign_turn` runs in every turn of the loop, `App.sign_beat` says when the next picture is due: nothing at all while it lies still.

## 17. A post beside its forum

- `pages/post.blood`. `a.open` is the post; the forum stands where a call does in `pages/beside.blood`: `chat_at()` is `.Beside` for both, and with it the edge, the least widths
  and the rule that search, pins and people take the place of the messages. `Prefs.post_w` is its width, 0 for `App.post_even`: two posts in a row stay in the forum where they fit.
- `App.is_forum()` asks whether the open channel is a forum, `App.forum_shows()` whether one is on the screen; `App.forum_home()` is that one and `App.forum_w()` its width.
- `App.place_post` runs in `enter` before the channel changes: a post of the forum on the screen will stand beside it (`a.forum.aside`), from elsewhere it has the page. While what
  was found in the whole server is open it has the page too, as there is no third place.
- One post after another is one step in the trail (`App.trail_instead`). Closing it does not ask Discord and puts nothing in another order; `App.keep_sight` keeps what is in sight when
  other posts stand in a row, and brings the list back to where it was.
- In a script: `pick` knows "Close the post", "Open whole", "Pins of the post"; `seen` has `beside`, `open`, `w`, `slide` and `text`.

## 18. Two lists of messages: a thread beside its channel

- `state/room.blood`. `App` holds one list of messages itself, the one that is worked in (`open`, `rows`, `edit`, `left`, …); where a second one is open it waits in `a.rest: Room`,
  which has the same fields. `App.turn()` exchanges the two, whole. `a.turned` says that the right one is worked in. **A new field that belongs to a list goes into `Room` and into `turn`.**
- So code that answers a click or news asks for `a.open` as ever and is right, as long as its list is turned to. That is done in few places: `App.do_here` (presses), `App.hear` with
  `turn_for` and `asked_in` (news and answers of Discord), `App.arrange`, `draw_two`, and the loop in `run.blood` (what is under the mouse, the line above what is new).
- A press says itself where it was: while a list is drawn `v.place` is `PLACE_LEFT` or `PLACE_RIGHT`, and `tap`, `tap_in`, `put_in` wrap their message in `Msg.Here`. A handler set directly with
  `v.on_click` or `v.on_input` inside a list has to go through `sited` or `sited_reply`. A press leaves its list worked in; what only passes (`msg_passes`) does not. Keys go to the one that is worked in.
- `App.page_open()` is the channel that has the page, `App.aside_open()` the thread beside it, `App.two()` whether there is one. What lights a line in the list of channels, `prefs.last`, the way the
  list is watched and what is kept for the next start go by the page.
- `App.seat` runs in `enter`: a thread of the channel on the page opens beside it (`open_aside`), anything else closes what stands there (`let_go`), and each keeps its draft. The place, the edge, the
  width (`Prefs.post_w`), the head with its cross and arrows, `close_post` and `post_whole` are those of a post beside its forum. `fit_lists` gives the thread the page where there is no room.
- What is opened in the panel belongs to the list it was asked in (`a.panel_of`, `turn_to_panel`); it covers the thread, and what is covered is not marked as read (`log_seen`).
- In a script: `seen` has `page` and `other` (what is written in the box that is not worked in); `pick` finds words in both lists, those of the one that is worked in first.

## The bar at the top of the window

`look/bar.blood` draws it, `App.own_bar` says whether there is one (Windows, unless `Prefs.native_bar`), `App.bar()` how high what stands above the page is, and
`App.barred` how far the page is moved down for it: `BAR` (32), the Teams look's 48 with the three buttons in it, or nothing over the whole screen.
`App.bar_places()` is what of it takes the mouse, the three buttons first; `WindowHost.set_bar` tells Windows that, and the rest of the bar moves the window.
The window stays one with a title for Windows: `bar_calc_size` and `bar_hit` in `pkg/ui/win/shell_win.c` only take the title's room and say what the mouse is on.
So nothing is asked of Krew while the mouse passes the empty bar. `KREW_TEST_BAR` is `1` for the bar where it would not be (with `--play`, on Linux, for pictures)
and `0` for Windows' own. `tools/bar.py` tries it with a real mouse, on a machine that nobody sits at.
Linux and macOS keep the bar of their desktop: `set_bar` does nothing there.
