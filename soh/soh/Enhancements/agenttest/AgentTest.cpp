/**
 * AgentTest.cpp
 *
 * Lets an external process (an AI agent, a script, a human with Notepad) drive and observe the game
 * without touching the keyboard. Everything is file based so it is inspectable with any tool:
 *
 *   <app dir>/agent-commands.txt   input  - one console command per line, appended by the driver
 *   <app dir>/agent-log.txt        output - "[agenttest] ..." markers, appended by this file
 *
 * <app dir> is where soh.exe lives (x64/Debug for local builds). Every marker also goes through
 * SPDLOG_INFO so it lands in logs/Ship of Harkinian.log alongside the engine's own output.
 *
 * Agent mode is decided once, on the first console-logo frame, from the environment variable
 * SOH_AGENT_TEST: "1" in the process environment -> the session is on until the process exits;
 * anything else -> the command file is never read and no hook writes a marker. The driver sets the
 * variable in its own shell before launching soh.exe, which inherits it; nothing persists on disk or
 * in the config. A stale agent-commands.txt is inert. (An `agenttest` command typed into the ImGui
 * console still writes agent-log.txt in any session, as it always has.)
 *
 * One thing survives outside agent mode, on purpose (sturdy-bassoon#97): EVENTS. The roomdist and
 * rs_music rings are still drained, and AgentTest_WriteMarker still takes gameplay code's lines
 * (rs_dialogue, rs_item, rs_quest) - but all of it goes to the engine log alone, under the same
 * "[agenttest] " prefix, so a human pass leaves a record of what the game did without growing a
 * marker file nobody is reading. That is the whole list: every other marker below is agent-only.
 *
 * Markers (all prefixed "[agenttest] "):
 *   session pid=<n>                      first console-logo tick, SOH_AGENT_TEST seen
 *   boot_to_play entrance=0x<hex>        console logo skipped, booting a debug save straight into play
 *   scene_loaded scene=0x<hex> entrance=0x<hex>
 *   ready scene=0x<hex> entrance=0x<hex> Link exists and Play_Init has finished; commands are consumed
 *                                        only after this, and it is re-emitted after every scene change
 *   pads blocked reason=background_at_launch
 *                                        before the first ready: "Allow background inputs" is off and the game
 *                                        is not the foreground window, so gamepads are blocked until it gains
 *                                        focus (sturdy-bassoon#338). Absent when the game had focus by then
 *   cmd <line> rc=<n> out=<text>         one line consumed from the command file. rc=-1 means the
 *                                        command does not exist; otherwise it is the handler's return
 *                                        (0 = success). Most SoH handlers print to the ImGui console
 *                                        rather than <text>, so out= is usually empty for them.
 *   perf fps=<f> ms=<f> sub_ms=<f> draws=<n> tris=<n> flushes=<n> tick_ms=<f> tick_max_ms=<f>
 *        mem_mb=<n> actors=<n> act_near=<n> act_mid=<n> act_far=<n> nodes=<used>/<max> cell_max=<n>
 *        cell_p95=<n> cells=<occupied>/<total> heap_kb=<free>/<total> colchk_at=<peak>/<max>
 *        colchk_ac=<peak>/<max> colchk_oc=<peak>/<max> colchk_rej=<at>/<ac>/<oc>
 *        dynapoly=<peak>/<max> dynapoly_rej=<n> fog=<near>/<far> wfog=<start>/<end>|off cap=<n>
 *        scene=0x<hex> frame=<n> ... frame_max_ms=<f> frame_late=<n> frame_gaps=<n> fi_ms=<f>
 *        tickf_ms=<f> ... tick3_ms=<f> rb_nr=<n> rb_late=0|1 tickup=<dddddd> tu_fill=<n> tu_sweep=<n> tu_hookpass=<n>
 *        settle=<0-2> settle_skip=<n> settle_full=<n> standdown=0|1 sd_stood=<n> sd_offlist=<n>
 *        firec=<0-2> fr_ops=<n> fr_ch=<n>
 *        npcmtx=<0-2> npc_bodies=<n>
 *                                        (the frame account, appended: the tick-carrying frame against
 *                                        the rest, the ImGui layer, EndFrame, the limiter, Present, the
 *                                        depth readback, GPU time, then the late readback's not-ready
 *                                        count and switch; one line each in EmitPerf and in
 *                                        AGENT_TEST_LOOP.md's perf field table)
 *                                        (frame_*: the longest gap between two frame attempts over
 *                                        the interval, and how many of frame_gaps ran past 1.2x the
 *                                        cap's frame - AgentTest_NoteFrameEnd, sturdy-bassoon#253;
 *                                        fi_ms: mean wall time a rendered frame spent in
 *                                        FrameInterpolation_Interpolate, which sub_ms excludes - #330)
 *                                        every PerfInterval ticks (0 disables). fps/ms = ImGui render
 *                                        framerate (capped by the FPS setting); sub_ms = mean wall time
 *                                        one rendered frame spent inside the Fast3D interpreter, and
 *                                        draws/tris/flushes = what the last rendered frame submitted -
 *                                        the render-side figures neither ms= (capped) nor tick_ms=
 *                                        (ends before submission) can show; tick_ms = game-tick CPU
 *                                        time, avg and max over the interval; mem_mb = working set;
 *                                        actors = resident actor count (summed over the category
 *                                        lists; equals actorCtx.total since sturdy-bassoon#45
 *                                        widened that field, which used to wrap past 255);
 *                                        act_near/act_mid/act_far = how "agenttest tiers" classified
 *                                        them last frame, all zero while it is off;
 *                                        cell_max/cell_p95 = per-subdivision-cell static collision
 *                                        list lengths (see RefreshCellStats); colchk_at/ac/oc =
 *                                        worst single-frame occupancy of the three collider
 *                                        subscription lists this interval against their caps, and
 *                                        colchk_rej = subscriptions refused because a list was
 *                                        full - a correctness headroom, since a refused collider's
 *                                        hits and bumps silently do not happen (sturdy-bassoon#49);
 *                                        dynapoly = worst BgActor-slot occupancy this interval
 *                                        against BG_ACTOR_MAX and dynapoly_rej = registrations
 *                                        DynaPoly_SetBgActor refused - a refused actor exists and
 *                                        draws but has no dynapoly collision (sturdy-bassoon#55);
 *                                        fog = lightCtx fogNear
 *                                        (fog-space 0..1000) / fogFar (world units - also the view's
 *                                        far clip plane); wfog = the world-unit fog band drawn this
 *                                        frame (start/end, world units; sturdy-bassoon#167), off when
 *                                        the fog is vanilla; cap = the fps target the render loop is
 *                                        actually holding to (InterpolationFPS after the vsync and
 *                                        MatchRefreshRate clamps), so an "uncapped" line proves itself
 *   room_changed from=<n> to=<n> frame=<n> pos=<x>,<y>,<z>
 *                                        the current room changed within a scene, and where Link stood on
 *                                        the tick it changed - transition-trigger latency is measured in
 *                                        units from the boundary, not in ticks
 *   roomdist <event>                     the distance-based room trigger requested or finished a room
 *                                        change (sturdy-bassoon#6 Exp 4), with the two centre distances
 *                                        that decided it
 *   rs_music <event>                     the zone music director did something (sturdy-bassoon#90).
 *                                        The one that matters is
 *                                        `transition from=<zone> to=<zone> track=<name> seq=0x<hex>
 *                                        audio_seq=<hex|none|unresolved> first_visit=<0|1> bag=<..>
 *                                        len_ms=<n> end_fade_ms=<n|global> reason=<why>
 *                                        fade_out=<units> fade_in=<units> gap=<ticks> rs=<x>,<y>
 *                                        pos=<x>,<y>,<z> n=<count> frame=<n>` - reason is dwell |
 *                                        activate | reassert | scene_load | teleport |
 *                                        override_release, fades are in 1/30 s units (the engine's
 *                                        own 8-bit field), rs= is RS absolute surface tiles and pos=
 *                                        OoT world units, so a rect can be checked against where
 *                                        Link actually was. `track=` NAMES THE TRACK - `0x3C` for a
 *                                        vanilla id, `rs:flute-salad` for an imported one (#90 P3) -
 *                                        because an id stopped identifying a track when imported
 *                                        ones arrived: they all carry the same placeholder, which is
 *                                        what `seq=` reports and what player 0 believes is playing.
 *                                        `audio_seq=` is the custom sequence number the path
 *                                        resolved to this boot, which moves between boots. Also
 *                                        `advance zone=<z> from=<name> track=<name> seq=0x<hex>
 *                                        audio_seq=<..> trigger=<duration|quiet> bag=<n>/<size>
 *                                        len_ms=<n> end_fade_ms=<n|global> fade_out=<units>
 *                                        fade_source=<track_end|global> ...` every
 *                                        time a multi-track zone's queue moves on WITHOUT the zone
 *                                        changing (sturdy-bassoon#90 P2) - `trigger` names which of
 *                                        the two triggers for the one end-of-track handler fired,
 *                                        `fade_source` whether the fade was the outgoing track's own
 *                                        ending or the global CVar, and
 *                                        `bag=` is the draw within the current shuffle bag, so a whole
 *                                        cycle reconstructs from the log with no polling. Advances are
 *                                        counted apart from transitions on purpose, so the negative
 *                                        assertion below is not polluted by a zone simply playing.
 *                                        Also `yield`/`track_gone`/`clock_reset`/`disabled`,
 *                                        `track_unresolved zone=<z> path=<p> error=<why>` when an
 *                                        imported track's path is not registered this boot (the zone
 *                                        then goes audibly quiet rather than playing something
 *                                        arbitrary), and `first_visit zone=<z>
 *                                        flag=<n> track=<name> reason=<why>` on the one tick a
 *                                        zone's one-shot opener is spent - which happens on
 *                                        ACTIVATION and so never fires for a boundary Link merely
 *                                        clipped. THE AGENT LOOP CANNOT HEAR ANYTHING - this channel
 *                                        is the only way a music phase closes without a human at the
 *                                        keyboard, and `warp_same_zone` is a teleport that landed in
 *                                        the zone Link was already in - deliberately NOT a switch.
 *                                        counting `transition` lines is how the negative is asserted:
 *                                        cross a boundary and come back inside the dwell window, and
 *                                        there must be ZERO of them
 *   rs_music <line>                      one line of MusicConsole_Run output per marker, from
 *                                        `agenttest music ...`. Same renderer as the human `rsmusic`
 *                                        console command, so the two cannot drift
 *   state scene=0x<hex> room=<n> entrance=0x<hex> pos=<x>,<y>,<z> yaw=<n> age=<adult|child> time=0x<hex>
 *         night=<0|1> rupees=<n> rupees_pending=<n> frame=<n> cam_at=<x>,<y>,<z> cam_eye=<x>,<y>,<z>
 *         cam_setting=<n> cam_mode=<n> cam_dist=<f> lbox=<cur>/<target> main_cam=<status>/<mode>
 *         zflags=0x<hex> name="<scene name>"
 *                                        rupees is gSaveContext.rupees and rupees_pending the
 *                                        accumulator Interface_Update drains into it one per frame
 *                                        (wallet-capped) - together they are the witness for a quest
 *                                        reward, since Rupees_ChangeBy only ever feeds the accumulator
 *                                        while a scene is loaded
 *                                        cam_* is the active camera: where it looks, where it sits,
 *                                        which CameraSettingType/mode is live, and the at-eye distance -
 *                                        the measurable form of "the camera is sitting on the floor
 *                                        looking up" (issue #38). lbox is the letterbox, current bar
 *                                        size / animation target; main_cam the main camera's status and
 *                                        mode, which differ from cam_* while a sub-camera holds the view;
 *                                        zflags Link's Z-target bits of stateFlags1 (0x10 hostile lock-on,
 *                                        0x8000 Z-targeting, 0x10000 friendly focus, 0x20000 parallel) -
 *                                        the readouts for the lock-on bars (#272). name is last and quoted
 *                                        because it is the only field that can contain a space
 *   trace <pre|post> frame=<n> lbox=<cur>/<target> pos=... prev=... velY=... lin=... bg=0x<hex> floorH=... yoff=...
 *         sf1..sf3=0x<hex> anim=0x<hex> trans=<n> rdown=<x>,<y>,<z> rdent=0x<hex> ... rot=<n> wyaw=<n> wny=<n>
 *         ledge=<type>/<timer>/<y> push=<ticks>/<hands> hud=<HUD_VISIBILITY_*> mma=<minimap alpha>
 *                                        per-tick Player diagnostic while "agenttest trace" is active: position,
 *                                        prevPos, velocity, bgCheckFlags, floor height, the model's draw offset
 *                                        above pos (shape.yOffset in world units: a ledge climb's lift, #179),
 *                                        state flags, anim movement
 *                                        flags, transition trigger and the void-out respawn point. "pre" is taken
 *                                        before the game tick runs, "post" after it (and after command consumption)
 *         cam_at=<x>,<y>,<z> cam_eye=<x>,<y>,<z> cam_dist=<f> cam_setting=<n> cam_mode=<n>
 *         cf=<n> cbr=<n> cpitch=<in>/<out> cslope=<raw>/<adj> cswing=<timer>/<on> ccol=<n> cidle=<n>
 *         cceil=<n> ceyey=<pre>/<post> cceily=<f> ccorner=<f> chold=<f> caty=<f> cdrop=<near>/<far> ch=<f>
 *         crel=<f> cprobe=yaw:<b>,oy:<f>,line:<poly>@<dist> near=<x>,<z>,f:<rise>#<poly>,v:<verdict>#<poly>@<y> far=...
 *                                        the active camera, then Camera_Normal1's last frame (cf= is the
 *                                        frame it ran; older than frame= means Normal1 was not running):
 *                                        which pitch branch ran (0 idle re-centre, 1 obstructed swing,
 *                                        2 follow), pitch in and out, the slope probe's answer and its
 *                                        eased value, the swing timer and flag, func_80046E20's collision
 *                                        case and the idle path's BG hit (-1 = did not run), the ceiling
 *                                        clamp's verdict (-3 wall first, -2 off, -1 nothing crossed, 0
 *                                        crossed but under the limit, 1 lowered, 2 lowered onto at) with
 *                                        eye y before/after, the ceiling it found, the
 *                                        ceiling over the wall hit when a wall came first (-1
 *                                        none), the hysteresis reach applied (0 when the
 *                                        last frame found no ceiling) and at.y, the slope probe's floors relative
 *                                        to Link's ground, the camera's player height, and how far the eye
 *                                        release held the eye back (0 = it did not; sturdy-bassoon #152,
 *                                        #155, #136, #174). Pitches are binangs (0x10000 = 360 degrees).
 *                                        cprobe= is the slope probe's last reading (#223): the yaw and height
 *                                        its line from the origin was cast at, the static poly that line
 *                                        reported (-1 none, -2 dynapoly; CameraIndoorTuning.h) and how far
 *                                        ahead it stopped; then per probe point x,z, the floor under it
 *                                        relative to Link's ground (-9999 none) and its poly, and the
 *                                        reachability verdict (codes in CameraIndoorTuning.h's
 *                                        CamProbePointDiag) with the poly and height its line stopped at
 *   octrace frame=<n> msg=<n> ocmode=<n> act=<n> song=<n> suns=<n> pb=<pos>,<state>,<btn> shown=<n> buf=<n>
 *         task=<n> eff=0x<id> trans=<n> time=0x<hex> speed=<n>
 *                                        per-tick ocarina diagnostic while "agenttest octrace" is active
 *                                        (sturdy-bassoon#162): message mode, ocarina mode and action, the song
 *                                        played, sunsSongState, the audio playback staff, the notes the message
 *                                        staff draws (shown) and its cursor (buf), the audio task count, the song
 *                                        effect actor alive (0 if none), the transition trigger, dayTime and
 *                                        gTimeSpeed. Taken after the tick's draw, before its Audio_Update
 *   ocstall ms=<n> at=<n> pb=<pos>,<state> task=<n>
 *                                        "agenttest ocstall" just held the game thread for ms, at=<n> ticks into
 *                                        a song's playback (sturdy-bassoon#162); pb/task are read before the hold
 *   fog op=<set|status|off> result=ok mode=<override|scene> near=<n> far=<n> color=<r,g,b> ...
 *                                        from "agenttest fog", one per line DistanceFogConsole.h documents;
 *                                        between a set and an off, the perf marker's fog= field carries
 *                                        whatever band is actually live
 *   kaleidoinput on=<0|1>                from "agenttest kaleidoinput": whether injected frames count while vanilla
 *                                        pause is up (sturdy-bassoon#111 stage 8)
 *   keepinput armed=<0|1>                from "agenttest keepinput": whether the walk/press in flight at the next
 *                                        scene load carries on through it (sturdy-bassoon#148)
 *   input_kept reason=scene_change frames_left=<n>
 *                                        a scene load that `keepinput` let the input in flight survive, instead
 *                                        of the usual `input_done reason=scene_change`
 *   altassets cvar=<0|1> live=<0|1>      from "agenttest altassets": cvar= is the AltAssets setting, live= is the
 *                                        resource manager's current state. They differ for one frame after a
 *                                        flip - OTRGlobals applies the CVar at the end of the next frame
 *   staticbake <line>                    one line of StaticBakeConsole_Run output per marker, from
 *                                        `agenttest staticbake [status|on|off|rebake|reset|link <a> <b>|
 *                                        sort on|off|props|scroll ...|clock ...|texclear|wind ...|xlu on|off|
 *                                        wobble ...|rigid [on|off]|shade [on|off]]`:
 *                                        `op=<sub> result=ok active=<0|1> setting=<0|1>
 *                                        registered=<n> baked=<n> rejected=<n> supported=<0|1> sort=<0|1>
 *                                        group=<0x..|none> scenes=<n> links=<n> scrolls=<n> wind_amp=<f>
 *                                        props_xlu=<0|1> wobble_strength=<f>` (group, scenes, links: the bake
 *                                        group held, #157; scrolls: textures registered to scroll, #187; wind:
 *                                        the frame's wind amplitude, #209; props_xlu: whether archive prop
 *                                        lists' translucent halves are drawn, #216; wobble: the frame's wobble
 *                                        strength, sturdy-bassoon#216 W).
 *                                        Same renderer as the human `staticbake` command
 *                                        (sturdy-bassoon#142), except that on/off here switch for the
 *                                        session only; the human command also saves setting= (#153).
 *                                        active=0 on a backend that cannot bake (supported=0). props adds
 *                                        one line per archive prop list (#171), one per list with
 *                                        scrolling draws, one per list with weighted (swaying)
 *                                        vertices and one per list with wobble (fading) vertices; scroll,
 *                                        clock, wind and wobble add their own lines (#187 A1, #209 W1,
 *                                        #216 W; every format is in StaticBakeConsole.h)
 *   colview <line>                       one line of ColViewerConsole_Run output per marker, from
 *                                        `agenttest colview [status|climb on|climb off]` (sturdy-bassoon#196):
 *                                        `op=<sub> result=ok enabled=<0|1> scene=<layer> bgactors=<layer>
 *                                        mode=<class|climb> vanilla=<n> noclimb=<n> hands=<n> other=<n>
 *                                        nonwall=<n> frames=<n>`: the Collision Viewer's climb colours and the
 *                                        polys the last drawn frame coloured, by wall type (0, 1, 13, other).
 *                                        Same renderer as the human `colview` command; ColViewerConsole.h
 *                                        documents the fields
 *   imgui <line>                         one line of ImGuiProbeConsole_Run output per marker, from
 *                                        `agenttest imgui status|dump [kind]|click [kind:]<label>|clickat <x> <y>|
 *                                        key <name>` (sturdy-bassoon#163): `op=<sub> result=ok|error ...`, and for
 *                                        dump one `item kind= x= y= w= h= value= disabled= visible= label="..."`
 *                                        per widget the menu drew last frame. Two more come from the probe itself,
 *                                        not from a command: `imgui op=delivered what=click|key ...` when a queued
 *                                        injection has gone into ImGui's IO, and `imgui op=edited kind=<k>
 *                                        value=<v> label="..."` when a widget helper reports it was operated -
 *                                        the widget's own code path, so the proof a setting changed through it
 *   mipmaps <line>                       one line of TextureMipsConsole_Run output per marker, from
 *                                        `agenttest mipmaps [status|archive|on|off|lod <max|mean|aniso>|bias <n>]`:
 *                                        `op=<sub> result=ok active=<0|1> setting=<0|1> supported=<0|1>
 *                                        lod=<max|mean|aniso> bias=<f> lists=<n> addrs=<n> mipped=<n>
 *                                        filter=<three_point|linear|none>` (sturdy-bassoon#146). on/off here
 *                                        switch for the session only; the human `mipmaps` also saves setting=.
 *                                        `archive` reports the archive prop textures instead (#171):
 *                                        `op=archive result=ok active=<0|1> textures=<n> mipped=<n>`, then
 *                                        `op=archive levels=<n> uploads=<n> texture=<path>` per texture
 *   quest <line>                         one line of QuestConsole_Run output per marker, from
 *                                        "agenttest quest ..." (sturdy-bassoon#58 P1): the Describe line
 *                                        `id=<n> name=<s> tier=<s> status=<s> steps=0x<mask>/<count>
 *                                        ordered=<0|1> available=<0|1> prereqs=<met|unmet>`, and for a
 *                                        mutating subcommand `op=<sub> id=<n> [step=<n>] result=<name>`
 *                                        first. Same renderer as the human `quest` command.
 *                                        P2 adds the journal surface: `journal <id|all> [runs]` emits
 *                                        `journal id=<n> ... visible=<n>` then `line[i]=para|item ...`
 *                                        with spans rendered as `[item:Egg]` and a checked row wrapped
 *                                        in ~tildes~; `runs` adds `run[i.r]=<style> emphasis=<name>`
 *                                        per run. `parse <text...>` is the markup probe
 *                                        (`op=parse result=ok|error error=<kind> pos=<n>`), and
 *                                        `badcheck` runs the registration gate over the malformed
 *                                        definition table (`bad[i]=<label> refused=1 problem="..."`).
 *                                        P5 adds `overlay [on|off|all|<id>]`, the on-screen journal
 *                                        overlay switch: `op=overlay enabled=<0|1> track=<all|n>
 *                                        drawn_entries=<n> drawn_lines=<n>`, drawn_* being what the
 *                                        LAST ImGui frame rendered
 *   rs_dialogue npc=<n> event=<open|close|choice> rule=<n> [index=<n> action=<name> a=<n> result=<name>]
 *                                        written by the quest-giver actor itself (sturdy-bassoon#58 P3), so
 *                                        an in-game conversation is assertable rather than screenshot-only:
 *                                        which character spoke, which rule produced the box, which option
 *                                        index was taken and what the quest API returned
 *   rs_item quest=<n> step=<n> event=<collect|suppressed> [result=<name>]
 *                                        `collect` is a quest item being picked up - the ONLY thing that
 *                                        sets a step, never a spawn. `suppressed` (P4) is the mirror: an
 *                                        item whose step is already set, refused at ShouldActorInit during
 *                                        scene load, so a collected item does not come back
 *   rs_stairs stair=<n> event=<open|choice|move_begin|room_request|room|moved|no_placement|landed|abort|refused|
 *             bad_placement|bump_start|bump_offer|bump_abandon|bump_ignored|bump_latch|bump_rearm> ...
 *                                        a staircase (sturdy-bassoon#147). `open`/`choice` come from the actor
 *                                        (which menu opened, `via=bump|talk`, which row was picked and where
 *                                        it goes), and so do the `bump_*` events of walking into it (#151 -
 *                                        STAIRCASES.md lists what each carries); the rest from the move
 *                                        controller in rs/stairs/Stairs.cpp as the move happens.
 *                                        `landed` is the one to assert on: `pos=` `yaw=` `room=` are where Link
 *                                        ended up, `floor_y=` and `ground=` that he is standing on something,
 *                                        `respawn=` `respawn_room=` where a void-out would now put him. Gameplay
 *                                        markers, so they reach the engine log in every session
 *   rs_interaction id=<n> event=<open|close|choice|node|text|bad_placement> ...
 *                                        an interaction trigger over a prop (sturdy-bassoon#183). `open` and
 *                                        `close` bracket one check (checks=, rule=, code=, x= y= z=);
 *                                        `text` comes from the textbox hook and names the interaction
 *                                        whose screen it rendered (screen=entry|node|reply|placeholder,
 *                                        via=player|msgctx), which is what proves two props in range
 *                                        each spoke their own line. Gameplay markers
 *   rs_interaction <line>                one line of RsInteractionConsole_Run output per marker, from
 *                                        `agenttest interaction ...` - always `op=...`, an indexed row or
 *                                        `case=...`, never `id=... event=...`
 *   rs_fire event=<spawn|lit|arrow_lit|stick_lit> lit= by= flag= size= hit= light= x= y= z=
 *   rs_fire event=bad_flag flag= params=
 *                                        an RS torch fire (sturdy-bassoon#232): `lit` names what lit it
 *                                        (by=stick|fire), `arrow_lit` an arrow it set burning, `stick_lit`
 *                                        a Deku stick it lit. Gameplay markers
 *   rs_animprop event=spawn copy= list= state=<ok|no_list|no_table|no_line|check|no_pose> poses= x= y= z=
 *   rs_animprop event=tex_evict frames= evictions=
 *                                        a flipbook prop (sturdy-bassoon#204 C4a): each copy once it spawns,
 *                                        with whether it found its pose lists; and the #172 texture-cache
 *                                        tripwire, once a scene. Gameplay markers
 *   rs_animprop <line>                   one line of RsAnimPropConsole_Run output per marker, from
 *                                        `agenttest animprop ...` - `copy idx=...` or `op=...`, never
 *                                        `event=...`
 *   rs_cropfield event=spawn field= state= tiles= blocks= x= y= z=
 *   rs_cropfield event=cut field= by=<blade|round|both|boomerang|console> count= tiles=<t,..> left= rolls= drops= items=<item00 id,..|->
 *                                        wheat Link can cut (sturdy-bassoon#320): each field once it spawns, and
 *                                        each cut, with what dropped. Gameplay markers
 *   rs_boomerang event=fetch item=<params, low byte> x= z=
 *   rs_boomerang event=home items=<n>
 *                                        an item the boomerang picked up on its way, and how many it gave Link as
 *                                        he caught it (sturdy-bassoon#320). Gameplay markers
 *   rs_cropfield <line>                  one line of RsCropFieldConsole_Run output per marker, never `event=...`
 *   rs_boat event=<spawn|helm_on|helm_off|blocked> x= y= z= yaw= speed= helm= blocked= surface=
 *                                        the sailing prototype's boat (sturdy-bassoon#256): spawned, the helm
 *                                        taken or let go, a move refused at the shore or a wall. Gameplay
 *                                        markers. Since #284 also capsize|sunk, and hit|hit_ignored|heal|hp_set|
 *                                        heart with kind= owned= source= ... hp= max= (boats/RsBoatHealth.cpp), and
 *                                        sunk_reason reason=<under_bed|cap|faded> ticks= y= floor= reach=
 *   rs_boat <line>                       one line of RsBoatConsole_Run output per marker, from
 *                                        `agenttest boat ...` - `boat idx=...` or `op=...`, never `event=...`
 *   rs_npc <line>                        one line of RsNpcModelConsole_Run output per marker, from
 *                                        `agenttest rsnpc ...` - `npc idx=...` or `op=...` (sturdy-bassoon#321)
 *   rs_balloon event=<spawn|controls_on|controls_off|liftoff|landed|blocked|abandoned|home> x= y= z= yaw= vy=
 *              speed= controls= landed= on_water= blocked= ground= height=
 *                                        the balloon prototype (sturdy-bassoon#274): spawned, the controls
 *                                        taken or let go, off the ground or down on it, a move or climb
 *                                        refused, left alone in the air, put back home. Gameplay markers
 *   rs_balloon <line>                    one line of RsBalloonConsole_Run output per marker, from
 *                                        `agenttest balloon ...` - `balloon idx=...` or `op=...`, never
 *                                        `event=...`
 *   rs_items event=<gain|take|key|ceremony> item= count= total= result= source=
 *                                        the inventory (sturdy-bassoon#286): a counted item gained or taken,
 *                                        a key item granted, a key item's get-item ceremony played. Gameplay
 *                                        markers, from any source (console, reward, dialogue, pickup, boat)
 *   rs_pickup event=<collect|float> item= key= count= once_flag= result=   (suppressed: item=<index> key= flag=)
 *                                        the inventory's actor: a pickup collected (result=full: some lost to the cap),
 *                                        a float over Link's head, a held key item or taken once-only pickup
 *                                        not built at scene load
 *   rs_items <line>                      one line of RsItemsConsole_Run output per marker, from
 *                                        `agenttest items ...` - `item token=...`, `key token=...` or `op=...`
 *   rs_trial event=<start|crate|out|in|finish|fail> ...
 *                                        the Barracuda Trial (sturdy-bassoon#289): a run started, a crate
 *                                        collected, Link out of or back in the area, finished, failed.
 *                                        Gameplay markers (rs/trials/RsTrial.cpp has each one's fields)
 *   rs_trial <line>                      one line of RsTrialConsole_Run output per marker, from
 *                                        `agenttest trial ...` - `crate n=...` or `op=...`, never `event=...`
 *   rs_fire <line>                       one line of RsFireConsole_Run output per marker, from
 *                                        `agenttest rsfire ...` - `fire idx=...` or `op=...`, never
 *                                        `event=...`
 *   rs_ambience <line>                   one line of RsAmbienceConsole_Run output per marker, from
 *                                        `agenttest rsambience ...` (sturdy-bassoon#275) - `op=...` or
 *                                        `emitter=...`
 *   lights <line>                        one line of LightsConsole_Run output per marker, from
 *                                        `agenttest lights ...` (sturdy-bassoon#233) - `op=...`, `tick ...`,
 *                                        `link ...` or a shadow tick `t=...` (#250)
 *   graph <line>                         one line of GraphConsole_Run output per marker, from
 *                                        `agenttest graph ...` (sturdy-bassoon#247) - `op=...` or `arena ...`
 *   rs_stairs <line>                     one line of RsStairConsole_Run output per marker, from
 *                                        `agenttest stairs ...` - always `op=...`, an indexed row or
 *                                        `last="..."`, never a line that starts `stair=... event=...`,
 *                                        so a grep for `rs_stairs stair=<n> event=` sees only events
 *   rs_warp tile=<n> event=<fired|refused|latch|rearm|bad_tile|move_begin|room_request|room|moved|landed|
 *           abort|move_refused> ...      a step warp (sturdy-bassoon#154): a tile that moves Link in place
 *                                        when he steps onto it. `fired` (to=, pick=, choices=) and
 *                                        `refused reason=<inert|moving|busy|airborne|disarmed|landing_only|
 *                                        aim>` come from the detector in rs/warps/Warps.cpp, once per contact
 *                                        per reason - `refused` is the marker that proves Link reached the
 *                                        tile. `latch`/`rearm` are the re-fire guard. The move's own lines
 *                                        come from the staircase controller, and `landed` is the one to
 *                                        assert on, with the same fields a staircase's carries; the
 *                                        controller refusing a warp's move is `move_refused result=`. Plus one
 *                                        `rs_warp event=loaded scene= table= tiles= ok= bad=` per scene that
 *                                        has a route table, and `rs_warp event=refused problem= scene= row=`
 *                                        when registration refuses a malformed table (bug class, at boot).
 *                                        Gameplay markers, in every session
 *   rs_warp <line>                       one line of RsWarpConsole_Run output per marker, from
 *                                        `agenttest warps ...` - `op=...`, an indexed row, or a quoted
 *                                        `last_*="..."`, never `tile=<n> event=...`
 *   rs_suns event=<begin|swap|done|abort> ...
 *                                        the Sun's Song changing the time in place in a custom scene
 *                                        (sturdy-bassoon#159, rs/time/SunsSong.h): `begin` (scene=, from=, to=,
 *                                        fill=, pos=), `swap` (time=, night=, total_days=), `done` (ticks=, time=,
 *                                        pos=), or `abort reason=scene_changed`. begin's and done's pos=
 *                                        agreeing is the "no teleport" claim. No rs_suns line after the song
 *                                        means vanilla reloaded the scene. Gameplay markers, in every session
 *   display window=<w>x<h> render=<w>x<h> aspect=<f> adv_res=<0|1> adv_aspect=<x>:<y> low_res=<n>
 *                                        from "agenttest display" (sturdy-bassoon#139): the OS window against
 *                                        the frame the game renders; aspect= is the game's, not the window's
 *   rs_quest quest=<n> event=on_complete a quest's optional completion callback ran (D12). It runs after the
 *                                        declarative rewards with the status already COMPLETE, so counting
 *                                        these markers is how a run proves a reward fired exactly once
 *   rs_menu boot button=START mask=0x<hex> bindings=<n> bound=<0|1> [hint=...]
 *                                        written once per session by the mod-owned pause interface
 *                                        (sturdy-bassoon#111) as soon as the control deck is up: the
 *                                        binding count of the button that opens it. That was N64 L
 *                                        until #138, which a GameCube pad cannot produce by default,
 *                                        so without this line an unbound trigger and a broken menu
 *                                        were indistinguishable. It is START now. Like the other
 *                                        gameplay markers it reaches the engine log in every
 *                                        session, agent mode or not
 *   rs_menu <line>                       one line of RsMenuConsole_Run output per marker, from
 *                                        `agenttest menu ...`. Same renderer as the human `menu`
 *                                        console command, so the two cannot drift. `rs_menu op=dump
 *                                        …` is the menu's whole observable surface: a full-screen
 *                                        panel has no gameplay side effect, so a screenshot alone
 *                                        cannot say which page the ring is on or whether the world
 *                                        is really frozen
 *   mark <text>                          echoed from "agenttest mark <text>"
 *   input_done [reason=scene_change|ocarina_not_listening]
 *                                        a walk/press/look/ocarina/song injection finished, or was cancelled:
 *                                        by a scene change (unless "agenttest keepinput" was armed for
 *                                        it), or by `song` giving up on the ocarina ever
 *                                        taking notes (sturdy-bassoon#161)
 *   input_suspended reason=<transition|pause> frames_left=<n> buttons=<list|none> game_press=0x<h> game_rel=0x<h>
 *   input_resumed frames_left=<n> buttons=<list|none> game_press=0x<h> game_rel=0x<h>
 *                                        a walk/press/look stopped counting frames mid-way (a transition, or
 *                                        vanilla pause without kaleidoinput) and started again. Its buttons
 *                                        stay held for the edges across the gap: no release, no second press
 *                                        (sturdy-bassoon#161). game_press/game_rel are the edges game code got
 *                                        that tick (gameState->input[0]) - the proof: neither may hold the
 *                                        injection's buttons. Once per gap, never per frame
 *   stats rolls=<n> sword_swings=<n>     from "agenttest stats": SoH's own gameplay counters (the Stats window)
 *   hold buttons=<list|none> [reason=scene_change]
 *                                        from "agenttest hold": the buttons now held under every injection
 *   ocarina_note pitch=<n> note=<A|CDOWN|CRIGHT|CLEFT|CUP|other>
 *                                        the ocarina started sounding a note - one line per note, whoever
 *                                        pressed it (sturdy-bassoon#161). pitch= is OcarinaPitch (D4=2, F4=5,
 *                                        A4=9, B4=11, D5=14); a flattened or sharpened note reads `other`
 *
 * Console command registered here:
 *   agenttest perf <ticks>                 set the perf marker interval (game ticks, 20/s); 0 disables
 *   agenttest state                        emit a state marker (scene, room, entrance, Link position and facing)
 *   agenttest goto <x> <y> <z> [yaw]       teleport Link, optionally set facing (s16 angle: 0=+Z, 16384=+X,
 *                                          -32768=-Z, -16384=-X); emits a state marker
 *   agenttest walk <frames> [sx] [sy] [buttons] [at_frame]
 *                                          hold the stick at (sx, sy) for N game frames (20/s); default 0,80 =
 *                                          full speed away from the camera. Optional buttons (comma list) land
 *                                          with a fresh press edge on the at_frame-th injected frame (default 1)
 *                                          and stay held to the end - e.g. "walk 80 0 80 A 40" rolls mid-run.
 *   agenttest walkyaw <frames> <yaw> [mag] walk toward a world yaw (s16, as goto's) at stick magnitude mag (default
 *                                          80), the stick re-aimed through the camera every frame
 *                                          Ends with input_done.
 *   agenttest look <frames> [rx] [ry]      hold the RIGHT stick (default 80,0) for N frames, left stick centred -
 *                                          SoH's free-look camera input. Ends with input_done.
 *   agenttest press <BUTTONS> [frames]     hold A,B,Z,R,L,START,DUP..,CUP.. (comma list) for N frames, default 2.
 *                                          "press Z" with nothing targeted re-centres the camera behind Link.
 *   agenttest hold [<BUTTONS>|none]        keep buttons held until `hold none`, under and between every other
 *                                          injection - "hold Z" then "walk 6 0 -80 A 3" is a backflip, Z held
 *                                          while A is tapped. Does not block the command channel; cleared at
 *                                          every scene load; applies only in normal play (accepted anywhere,
 *                                          inert on the title screen). With no argument it only reports
 *   agenttest stats                        one "stats" marker: SoH's roll and sword-swing counters - the count of
 *                                          an action where a position only shows its result
 *   agenttest ocarina <NOTES> [hold] [gap] play notes on the ocarina that is already out: a comma list of
 *                                          A,CDOWN,CRIGHT,CLEFT,CUP (or D4,F4,A4,B4,D5), each held `hold`
 *                                          frames (default 6) then released `gap` frames (default 4). Each note
 *                                          is pressed on whichever button the ocarina maps it to, custom
 *                                          ocarina controls included. Counts frames under vanilla pause too, so
 *                                          it plays the pause menu's play-along. Ends with input_done
 *   agenttest song <name>                  take the ocarina out if it is not (its C-button), wait until it
 *                                          takes notes, then play a named song: zelda epona saria sun time
 *                                          storms minuet bolero serenade requiem nocturne prelude. With either
 *                                          pause menu up (a play-along) it skips the take-out and waits. Ends with input_done;
 *                                          `input_done reason=ocarina_not_listening` if the ocarina never got
 *                                          ready (sturdy-bassoon#161)
 *   agenttest rooms                        one "transition idx= id= rooms=A,B pos= rotY=" marker per transition
 *                                          actor in the scene: where the room boundaries are
 *   agenttest camclear                     one "camclear" marker: whether the active camera's near clip plane
 *                                          crosses collision (near_hits of its 4 corners + centre, and which),
 *                                          and the eye's clearance to the nearest poly in 26 directions within
 *                                          32 units. The measurable form of "walls clip" (sturdy-bassoon#103)
 *   agenttest ray <kind> x0 y0 z0 x1 y1 z1  one "ray" marker: the first poly the engine's line test of that
 *                                          kind meets from (x0,y0,z0) to (x1,y1,z1) - projectile (arrows),
 *                                          entity (Link), hookshot or boomerang (the boat's shot test, #262),
 *                                          camera, or any - with the hit point,
 *                                          distance and the poly's exclusion flags (sturdy-bassoon#145)
 *   agenttest time <dawn|day|dusk|night|value>  set the time of day: dayTime and skyboxTime together, plus
 *                                          nightFlag by the engine's own threshold (night when > 0xC000 or
 *                                          < 0x4555). Presets dawn=0x4000, day=0x8000, dusk=0xC001, night=0;
 *                                          value is 0..65535, decimal or 0x-hex. Emits a state marker
 *   agenttest eventflag <flag> [on|off]    read or set an event flag (eventChkInf), 0x-hex ok; writes
 *                                          `eventflag flag=0x<n> set=0|1`. 0x69 refills adult Lake Hylia.
 *                                          Re-enter the scene after a change: most are read at load
 *   agenttest sunssong                     finish a Sun's Song without the ocarina: sets sunsSongState to START,
 *                                          as Oceff_Spot does, and the next Interface_Update takes it from there -
 *                                          in place in a custom scene (rs_suns markers), by reload elsewhere.
 *                                          Refused (rc=1) outside normal play. The shortcut: `song sun` plays
 *                                          the real thing
 *   agenttest display                      one "display" marker: window size, render size, the game's aspect and
 *                                          the resolution settings that decide it (sturdy-bassoon#139)
 *   agenttest env                          one "env" marker: the outdoor lighting's light configs, the four
 *                                          light settings they blend and whether one is past the scene's table
 *                                          (oob=1), the storm state and the resulting ambient and fog
 *                                          (sturdy-bassoon#164)
 *   agenttest trace <ticks>                emit a "trace" marker pair (pre/post) around each of the next N game
 *                                          ticks (0 cancels, max MAX_TRACE_TICKS). The tick the command lands in
 *                                          contributes its post only. Diagnostic for teleport/movement bugs
 *   agenttest octrace <ticks>              emit one "octrace" marker after each of the next N game ticks (0
 *                                          cancels, max MAX_TRACE_TICKS). Arm it BEFORE `song`: no command is
 *                                          read while a song's notes are being injected
 *   agenttest ocstall <ms> <tick> | off    once, <tick> ticks into the next song playback (MSGMODE_DISPLAY_SONG_
 *                                          PLAYED), hold the game thread for <ms> (1..2000) while the audio
 *                                          thread keeps running: the hitch that ends a playback early
 *                                          (sturdy-bassoon#162). Arm it before `song`, like octrace
 *   agenttest cutscene <index> | off       arm the NEXT scene load to enter on a cutscene layer, the way a scene
 *                                          whose opening is a cutscene does. index is 0xFFF0..0xFFFF (0..15 is
 *                                          accepted as the layer number and offset for you). "off" clears both
 *                                          the queue and the live index - warping out of a cutscene leaves the
 *                                          latter armed, and the next load would silently be a cutscene entry.
 *                                          The entrance's table group must actually have that many rows or the
 *                                          load lands in a neighbouring scene - Temple of Time (0x53) has 11
 *                                          and is the safe default target
 *   agenttest fog <near> <far> [r g b] [max=<m>] | status | off
 *                                          the human `fog` command's renderer (distancefog/DistanceFogConsole.h,
 *                                          sturdy-bassoon#144): override the scene's fog band and far clip plane,
 *                                          optionally pinning the colour, or hand them back. near is fog-space
 *                                          (0..1000, nonlinear; the scene path clamps at 996, which at far 12800
 *                                          starts the fog ~2k units out); far is world units (100..12800) and is
 *                                          also the view's zFar, so pulling it in genuinely un-draws geometry past
 *                                          it. Replaces only the fog - the lights keep following "agenttest time"
 *                                          and the weather. A scene load hands fog back, so re-apply after each
 *                                          entrance - which is also the safety net against leaking into a later run
 *   agenttest fog world <start> <end> [r g b] [clip=<c>]
 *                                          world-unit fog (sturdy-bassoon#167): linear in view depth, clear to start
 *                                          and complete at end (world units), in any scene; clip= the far clip,
 *                                          else the scene's. "fog off" hands back to the scene's own rows if it has
 *                                          them, else to vanilla
 *   agenttest fog haze [<H> <F>|off|on|scene|status]
 *                                          the horizon haze band (sturdy-bassoon#168): under world-unit fog, the fog
 *                                          colour over the sky up to H degrees above the horizon, fading over F more;
 *                                          one `fog haze op=haze ...` marker (DistanceFogConsole.h has the fields)
 *   agenttest keepinput [on|off]           ONE-SHOT: the walk/press in flight at the NEXT scene load is not cancelled
 *                                          by it but carries on in the new scene - a stick held through a load, as
 *                                          a player holds one through a step warp to another scene (sturdy-bassoon
 *                                          #148's latch). Frames still count only while Player reads them, so the
 *                                          load itself uses none. Disarmed by that load whether or not an input
 *                                          was in flight, so it never leaks into a later one
 *   agenttest kaleidoinput [on|off]        let injected frames (walk/press) count while vanilla pause (kaleido) is up.
 *                                          OFF by default and off again at every scene load: normally a frame only
 *                                          counts when Player reads it, so a `press START` that opens kaleido never
 *                                          finishes and wedges the command channel. ON, kaleido reads the injected
 *                                          stick and buttons like a pad (it takes stickRelX/Y from input->rel), so a
 *                                          run can open vanilla pause, move its cursor and close it again - the
 *                                          vanilla half of the pause scroll's differential tests (sturdy-bassoon#111
 *                                          stage 8; `menu kaleido` reads the cursor). Still no frames count mid-
 *                                          transition. With no argument it only reports. `ocarina`/`song` need
 *                                          none of this: their frames always count under pause
 *   agenttest altassets [on|off]           flip SoH's alt-asset setting (the texture pack, OoT Reloaded here) the
 *                                          way the mods menu's checkbox does; with no argument it only reports.
 *                                          Writes the CVar, so it SURVIVES the session - put it back. Exists so a
 *                                          run can check that an alt-asset toggle still swaps textures with
 *                                          Fast3D's texture-path memo on (sturdy-bassoon ENGINE_BUDGETS.md,
 *                                          "Texture binds per frame")
 *   agenttest imgui status|dump [kind]|click [kind:]<label>|clickat <x> <y>|key <name>
 *                                          drive the ImGui menu (sturdy-bassoon#163) - the one input path the
 *                                          pad injection above cannot reach. `key Escape` opens the Esc menu;
 *                                          `dump` lists what it drew last frame by label; `click` operates a
 *                                          widget by label. A setting changed this way is written to the config
 *                                          and SURVIVES the session - put it back. ImGuiProbeConsole.h has the
 *                                          grammar, SohGui/ImGuiProbe.h the mechanism
 *   agenttest tiers <near> <mid> <n> [mitb] [drawcull] | off
 *                                          arm the distance-tiered actor update prototype (sturdy-bassoon#6
 *                                          Exp 2): full update inside <near>, every nth frame (staggered per
 *                                          actor) out to <mid>, skipped beyond it. mitb=1 scales the shared
 *                                          SkelAnime and velocity-integration paths by the skipped-tick count
 *                                          so throttled vanilla actors keep wall-clock speed; drawcull=1 also
 *                                          skips the per-actor draw-pass work past <mid>. "off" restores the
 *                                          vanilla path. Per-tier counts ride the perf marker's act_* fields
 *   agenttest roomdist [hysteresis] | off
 *                                          arm the distance-based room trigger (sturdy-bassoon#6 Exp 4):
 *                                          each tick, pick the room whose centre is nearest Link and drive
 *                                          Room_RequestNewRoom when it differs from the current one.
 *                                          hysteresis (world units, default 0) is how much closer the
 *                                          candidate must be before the change is taken. While armed the
 *                                          En_Holl planes stand down, so the two triggers are measured one
 *                                          at a time
 *   agenttest kill <actor>                 Actor_Kill every live instance of one actor (ActorDB name or
 *                                          number), never the player; emits "kill id=0x<id> n=<count>" and
 *                                          returns rc=1 when n=0. Ends an encounter the loop cannot fight
 *                                          (sturdy-bassoon#90 P5): Destroy runs on the next Actor_UpdateAll,
 *                                          as after a death, so a mini-boss's music release fires
 *   agenttest lateread [on|off|status|trace <ticks>]
 *                                          the late depth readback (Fast::gLateDepthReadback; on by default
 *                                          in every launch): the sun's lens flare and the glow lights read
 *                                          depth a tick late instead of waiting for the GPU. off/on switch
 *                                          it for this session only, for an A/B; DX11 only, the other
 *                                          backends always read synchronously. Emits "lateread on|off";
 *                                          trace: one "lateread trace" line a tick
 *   agenttest tickup [on|off|status]|[memo|cosm|hooks|dlist|npc|model|verify <0|1>]...
 *                                          the six per-tick jobs skipped while nothing has changed (on by
 *                                          default in every launch): Link's by-name lookups, the cosmetics
 *                                          sweep, the queued-hook cleanup, every other display list drawn by
 *                                          name, an RS NPC's archive lookups, a quest-giver's search for its
 *                                          model. Session only. verify 1 looks every remembered answer up
 *                                          afresh and counts the ones that differ. Emits "tickup memo= cosm=
 *                                          hooks= verify= hits= fills= clears= stale= entries= buckets=
 *                                          sweeps= hook_passes= hook_left= dlist= npc= model= npc_hits=
 *                                          npc_fills= npc_stale= model_hits= model_stale=", counts since
 *                                          launch (hits= to buckets= are memo's and dlist's together); every
 *                                          stale= must stay 0
 *   agenttest settle [status]|off|on [refresh]|verify [refresh]
 *                                          the settled floor check (RsSettle.h; on by default in every launch):
 *                                          an Rs_Npc or Rs_ItemPickup standing still skips its move and floor
 *                                          check, but for one full check every refresh ticks (20). Session
 *                                          only; off/on/verify zero the counts. verify runs the check anyway
 *                                          and counts the ones that changed the actor. Emits "settle mode=
 *                                          refresh= skips= full= wake_moved= wake_pushed= wake_dyna=
 *                                          wake_resumed= wake_refresh= mismatches=": skips= and full= over the
 *                                          tick just run, the rest since the last switch; mismatches= must stay 0
 *   agenttest standdown [status]|off|on [<collider> <update> <band>]
 *                                          the far-actor stand-down (RsStandDown.h; on by default in every
 *                                          launch): past <collider> units from Link (1000) an Rs_Npc or
 *                                          Rs_ItemPickup keeps its collider off the OC list, past <update>
 *                                          (1200) an idle, still one skips its update, and a gate opens again
 *                                          <band> units (100) nearer than it closed. Session only; off/on zero
 *                                          the counts, and a bare on restores the distances. `settle off` and
 *                                          `verify` do not reach a stood-down actor: switch this off too. Emits "standdown mode= collider= update= band= updates=
 *                                          stood= offlist= closes= opens= downs= wake_near= wake_moved=
 *                                          kept_busy=": the first three counts over the tick just run, the
 *                                          rest since the last switch
 *   agenttest firec [status]|off|on|verify
 *                                          how a tick's matrix operations are recorded for the in-between
 *                                          frames (frame_interpolation.h): on, the default in every launch,
 *                                          in flat arrays; off, in a tree of maps, the control; verify, in both,
 *                                          comparing every in-between frame. From the next tick, session
 *                                          only; a switch zeroes the counts. Emits "firec mode= ops= children=
 *                                          kb= new= gone= unpaired= verify_frames= verify_mtx= verify_pal=
 *                                          bad=": ops= and children= are the last tick's, kb= what the arrays
 *                                          hold, new= and gone= the children only one of two ticks had; bad=
 *                                          must stay 0
 *   agenttest benchcheck <actor>           every live copy of an actor (ActorDB name): emits "benchcheck
 *                                          actor= n= grounded= on_dyna= ymin= ymax= poshash=", poshash= a hash
 *                                          of every position's bits, newest copy first
 *   agenttest benchnudge <actor> <dx> <dy> <dz> [vy]
 *                                          moves every live copy and adds vy to its upward speed, as a
 *                                          teleport or a throw; emits "benchnudge n=", rc=1 when n=0
 *   agenttest music [status|where|zones|scenes|bags|firstvisit|players|on|off|dwell <s>|fadeout <s>|
 *                    fadein <s>|baseline|tracks|testplay <track> <placeholder> [fade_in_s]|teststop [s]|
 *                    combat [status|add <actor>|remove <actor>|clear|policy opt_in|vanilla]]
 *                                          the zone music director's console surface (sturdy-bassoon#90).
 *                                          `where` is the one to reach for first: it prints Link's
 *                                          position in OoT world units AND in RS absolute surface tiles,
 *                                          plus which zone wins there, which is how a zone rect gets
 *                                          checked against where he actually is. dwell/fadeout/fadein
 *                                          write the CVars (there is no `set` command in this build) and
 *                                          echo what the engine will really get - a fade is an 8-bit
 *                                          field in units of 1/30 s, so it clamps at 8.5 seconds.
 *                                          `baseline` bookmarks the transition count and `status`
 *                                          reports transitions=/baseline=/since=; it does NOT zero the
 *                                          counter, which is what makes "the count did not move" a
 *                                          strong assertion (it was called `reset` through P0 and never
 *                                          reset anything). `firstvisit` reports each one-shot opener's
 *                                          world flag and whether it has been spent - clear one with
 *                                          `agenttest worldflag <n> 0` to re-test. `bags` prints each
 *                                          zone's shuffle bag - the shuffled order, how far through it
 *                                          the zone is, what it played last - for reading a bag at a
 *                                          moment; a whole bag CYCLE is reconstructable from the
 *                                          `advance` markers alone, which is what a run asserts on,
 *                                          because polling costs a round trip per sample and a cycle
 *                                          runs for minutes. `tracks`/`testplay`/`teststop` are the
 *                                          imported-RS-track probe (sturdy-bassoon#91) and bypass the
 *                                          director; MusicConsole.h documents them
 *   agenttest worldmap [status]|storey ground|all|current|below|debug off|whole|link|block <w> <h>|pixel <x> <z>
 *                                          the world map image (sturdy-bassoon#298): one
 *                                          `rs_worldmap op=...` marker a line, as WorldMapConsole.h lists
 *   agenttest rssprite [status]|info <token>|show <token> <x> <y> [<w> [<h>]]|layout|filter bilerp|point|blend xlu|cutout|panel on|off|clear
 *                                          the RS sprite debug draw (sturdy-bassoon#297): one
 *                                          `rs_sprite op=...` marker a line, as RsSpritesConsole.h lists
 *   agenttest minimap [status]|icons|mode north|rotate|radius <tiles>|default|filter bilerp|point|snap on|off
 *                     |walls image|lines|wallwidth|diagwidth|diagstrength <n>|default|walledge crisp|soft (#364)
 *                                          the round HUD minimap in RS scenes (sturdy-bassoon#306): one
 *                                          `rs_minimap op=...` marker a line, as RsMinimapConsole.h lists
 *   agenttest gear [list]|give <token>|take <token>|equip <token> [b|cleft|cdown|cright]|unequip <token>
 *             |arrows [<count>|capacity <n>|tier <n>|drop <count>|roll <drop> <times>]
 *             |icon [reload [token]|watch on|off]
 *                                          RS weapons that are items of their own (sturdy-bassoon#340): one
 *                                          `rs_gear ...` marker a line, as RsGearConsole.h lists
 *   agenttest wield [status]|roll <name> <degrees>|roll list|
 *             stretch <percent>|bend <degrees>|slim <percent>|lean <degrees>|left <units>|arrow <units>
 *                                          how that gear is drawn (sturdy-bassoon#340): one `rs_wield op=...`
 *                                          marker, as RsWield.h lists. status counts the draws
 *   agenttest rstext status|list [prefix]|get <key>|reload
 *                                          the text files behind {text:key} (sturdy-bassoon#170): one `rs_text ...`
 *                                          marker a line, as TextConsole.h lists
 *   agenttest region get|set <uk|us>|toggle|expand <text...>|overlay [on|off]
 *                                          the save file's FLOOR CONVENTION (sturdy-bassoon#94), which
 *                                          decides whether rs/ prose calls the storey at ground level
 *                                          the ground floor (UK) or the first floor (US). `expand`
 *                                          prints a sentence under BOTH conventions in one command -
 *                                          the substitution grammar, directly. `get` reports whether
 *                                          the live value came from a save file or is the default,
 *                                          which is what makes a persistence leg assertable. Because
 *                                          `npc dump`/`npc resolve` print the COMPOSED body, `region
 *                                          set us` followed by one of those asserts what a player
 *                                          would actually read
 *   agenttest worldctx get|set <unset|solo|0xNN>|pick <map>|scenes <map>
 *                                          the save's WORLD CONTEXT (sturdy-bassoon#173 F5): which
 *                                          scene a staircase or warp tile into a map held by several
 *                                          scenes loads. `pick` says what a trip to a map would load
 *                                          from here; the context's own `rs_worldctx event=scene|set`
 *                                          markers say when a scene set or left it. WorldConsole.h
 *   agenttest swim status|on|off|length <s>|default|budget <ticks>|drown|refuge here|clear|points
 *                                          SWIM STAMINA (sturdy-bassoon#257): the budget, the switch,
 *                                          the length, a forced drown, the refuge and the drown points.
 *                                          `rs_swim op=` lines answer; SwimStamina.cpp writes
 *                                          `rs_swim event=drown|respawn|landed|refuge_set|refuge_cleared`
 *                                          on its own. SwimConsole.h
 *   agenttest stairs list|dump <id>|menu <id> <row>|where|go <id> <row>|status|fade [ticks|default]|
 *                    bump [on|off|default|hold <ticks|default>]|actors|badcheck
 *                                          staircases (sturdy-bassoon#147): the menu-driven storey
 *                                          move. `go` runs the same move a staircase's menu does, with
 *                                          no conversation to drive; `where` says which storey of each
 *                                          staircase in the scene Link is standing on, and `fade <n>`
 *                                          overrides the default 6-tick fade - `fade 0` is a hard cut,
 *                                          `fade default` clears the override, which persists. `bump`
 *                                          switches walking into a staircase (#151) and sets its hold,
 *                                          overrides that persist the same way.
 *                                          StairConsole.h documents every line; the move's own
 *                                          `rs_stairs stair=<n> event=...` markers are listed with the
 *                                          other gameplay markers above
 *   agenttest interaction status|list|describe <id>|badcheck|spawn <id> <n> [dist] [cols] [spacing]|clear
 *                                          interactive props (sturdy-bassoon#183): the resident triggers,
 *                                          the code table, one interaction's resolved rule, the registry's
 *                                          planted refusals, and #117's cost bench laid out with real
 *                                          triggers. InteractionConsole.h documents every line
 *   agenttest animprop status|list|pose <k|rest|clock>|reset|pick <tick|frame|default>|
 *                      trace [<idx> <frames>]|selftest [plant]|plant [off|unheld]
 *                                          the flipbook props (sturdy-bassoon#204 C4a): copies, found or not,
 *                                          drawn and culled, pose changes; each copy's clock and last pose;
 *                                          every copy held on one pose for a planted control. Since C4b: where
 *                                          the pose is picked (this session only), a per-frame pose trace, the
 *                                          two picks' self-test and the recorder's planted refusal.
 *                                          RsAnimPropConsole.h documents every line
 *   agenttest boat list|spawn [<x> <z> [<yaw>]]|probe <x> <z>|water <x0> <z0> <x1> <z1> <y>|water clear|board [<idx>]|helm on|off [<idx>]|drive <t> <turn> <ticks>|
 *                  lakehylia [on|off]|lakelevel [full|drained]|cam [..]|hud [on|off]|cull [on|off]|clear|
 *                  fitout [..]|upgrades|build <u>|grant <u>|look <kind> [..]|own <kind> 0|1|fit <kind> <slot> <tier>|
 *                  where|docks|stow <kind>|all|place <kind> <x> <z> [<yaw>]|takeout|putaway|fetch|repair <kind> [<dock>]|
 *                  hp [<kind> <n>|full]|damage <n> [<source>] [<idx>]|capsize [<idx>]|heart here|list|clear|
 *                  fade <0-255>|off [both|depth|colour]|sinkfade [on|off]
 *                                          the sailing prototype's boats (sturdy-bassoon#256): where each is,
 *                                          its speed, helm and why it last stopped; put one down, stand Link
 *                                          at its tiller, take the helm, steer it without the pad. Since #263
 *                                          the save's boats: owned, fitted, built (boats/RsBoatFitConsole.h).
 *                                          Since #282 where they are and the piers' operations
 *                                          (boats/RsBoatDock.h). Since #284 their HP (boats/RsBoatHealth.h).
 *                                          RsBoatConsole.h documents every line
 *   agenttest rsnpc status|blend [on|off|default]|fade [<s>|default]|play <idx|all> <name>|palette [on|off]|
 *                    mtx [on|off|verify|room <slots>|room default]
 *                                          RS NPC models (sturdy-bassoon#321, #314): how each moves (blending RS
 *                                          frames or RS's own steps) and an override for all, the cross-fade
 *                                          between sequences, and play starts an attack, a defend or a death.
 *                                          RsNpcModelConsole.h documents every line
 *   agenttest balloon list|spawn [<x> <z> [<yaw> [<height>]]]|board [<idx>]|controls on|off [<idx>]|
 *                  drive <t> <turn> <lift> <ticks>|tune [..]|cam [..]|abandon [sink|hang|home]|field [on|off]|clear
 *                                          the balloon prototype (sturdy-bassoon#274): where each is, its
 *                                          height, climb rate, speed and why it last stopped; put one down,
 *                                          stand Link at its controls, fly it without the pad.
 *                                          RsBalloonConsole.h documents every line
 *   agenttest items list|give <item> [n]|take <item> [n]|set <item> <n>|reset|float <item> [n]|
 *                  spawn <item> [n] [once <flag>]|hud [on|off]|groundcount [on|off]
 *                                          the inventory (sturdy-bassoon#286): every counted item's count and
 *                                          key item's flag; give, take and set them; a pickup or the float over
 *                                          Link's head on demand. RsItemsConsole.h documents every line
 *   agenttest trial status|start <swordfish|shark|marlin>|reset|crates|goto <0-35>
 *                                          the Barracuda Trial (sturdy-bassoon#289): the run's state, start one,
 *                                          the crates, put the skiff in front of one. RsTrial.h documents every line
 *   agenttest rsfire list|pool|distance [<n>|default]|glow [on|off|default]
 *                                          the RS torch fires (sturdy-bassoon#232): where each is, its size,
 *                                          lit and by what, its world flag, whether it holds a light node,
 *                                          whether it is awake and drawn; the scene's light nodes against
 *                                          the pool's cap; and (#243) the fires' draw distance and glow
 *                                          halo, set live for every fire.
 *                                          RsFireConsole.h documents every line
 *   agenttest rsambience [status]|on|off|max [<n>|default]|radius|gain <emitter|all> [<v>|default]
 *                                          the area ambience experiment (sturdy-bassoon#275): each emitter's
 *                                          distance, radius, gain and whether its sound is playing, and the env sfx
 *                                          bank's requested/playing counts in any scene. RsAmbience.h
 *                                          documents every line
 *   agenttest lights [status]|sunfirst [on|off|default]|pool [<n>|default]|shadow [clear]|shadowsmooth ...|
 *                    shadowrate ...|shadowpulse ...|shadowinterp [clear|on|off|default|pair <..>|probe <..>]
 *                                          the scene's point lights (sturdy-bassoon#233): nodes held against
 *                                          the cap, inserts refused, the last tick's bind walk, Link's bound
 *                                          lights by kind; the sun-first bind switch; a session-only pool cap
 *                                          for the vanilla-32 control; Link's feet shadows a tick at a time and
 *                                          their smoothing (#250); the shadows' frame interpolation, its probe
 *                                          and switches (#254). LightsConsole.h documents every line
 *   agenttest graph [status]|reset|cap <opa|xlu|overlay> [<words>|default]|failsafe [on|off]
 *                                          the frame's display-list arenas (sturdy-bassoon#247): each arena's
 *                                          use, peak and largest actor draw; actors the guard skipped and
 *                                          frames the backstop repaired; session-only caps and a fail-safe
 *                                          switch for the planted pre-#247 layout. GraphConsole.h documents
 *                                          every line
 *   agenttest warps list|dump|where|status|badcheck
 *                                          step warps (sturdy-bassoon#154). `dump` is every warp tile
 *                                          in this scene as the scan found it - where it is, where it
 *                                          lands Link, whether it is armed, why any is inert - and
 *                                          `where` is the tile under Link with what the guards read.
 *                                          WarpConsole.h documents every line; the tiles' own
 *                                          `rs_warp tile=<n> event=...` markers are listed above
 *   agenttest menu open|close|page <n>|primary [custom|vanilla]|sweep [l|r]|level [down|up]|
 *                filler [n]|stress [<n> [same]|off|memo <on|off>]|
 *                cursor [left|right|up|down|select|<id>]|probe [on|off]|kaleido|equips|hud|flight ...|song|
 *                inv <kind> <a> <b>|namepanel ...|dump
 *                                          the mod-owned pause interface (sturdy-bassoon#111) - the
 *                                          RS-style scroll that opens beside vanilla pause rather
 *                                          than inside it. `open`/`close` drive it, `page` selects
 *                                          one of the registered pages (1-based, and the number
 *                                          always matches the page's own title), and `primary`
 *                                          decides which menu START opens - a subcommand because
 *                                          there is no console `set`. `dump` is the one that
 *                                          matters: a full-screen menu has no gameplay side effect
 *                                          to observe, so without it a run's only evidence is a
 *                                          screenshot, which cannot say which page the ring is on
 *                                          or whether the world is really frozen. Its
 *                                          `stick_frames=` counts frames on which input reached the
 *                                          game WHILE frozen, which is what makes "Link did not
 *                                          move" a challenged negative rather than an untested one
 *   agenttest mark <text>                  write a marker, for bracketing checkpoints in the log
 *
 * Command-file consumption pauses while an injection is in progress, so queued lines run in order.
 * Injection details: the stick replaces the real pad's stick, buttons are OR-ed onto the real pad's
 * buttons, frames are counted only when Player_Update will read them (not paused, not mid-transition),
 * a scene change cancels the injection, frames are capped at MAX_INPUT_FRAMES, and none of it shows in
 * the ImGui Input Viewer (which renders the raw pad).
 *
 * See sturdy-bassoon/docs/reference/AGENT_TEST_LOOP.md for the driver-side protocol.
 *
 * Author: Spencer (with Claude)
 * Created: 2026-08-21
 */

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <ctime>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <algorithm>
#include <utility>

#include <imgui.h>
#include <spdlog/spdlog.h>
#include <ship/Context.h>
#include <ship/debug/Console.h>
#include <ship/window/Window.h>
#include <fast/PerfCounters.h>
#include <fast/backends/gfx_rendering_api.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <libultraship/bridge/controllerbridge.h>
#include "soh/OTRGlobals.h"
#include "soh/frame_interpolation.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/cvar_prefixes.h"
#include "soh/util.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/Enhancements/actortiers/ActorTiers.h"
#include "soh/Enhancements/roomdist/RoomDist.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/cosmetics/CosmeticsEditor.h"
#include "soh/Enhancements/rs/music/MusicConsole.h"
#include "soh/Enhancements/rs/music/ZoneDirector.h"
#include "soh/Enhancements/worldstate/WorldFlags.h"
#include "soh/Enhancements/rs/quest/QuestStore.h"
#include "soh/Enhancements/rs/quest/QuestPredicate.h"
#include "soh/Enhancements/rs/quest/Quest.h"
#include "soh/Enhancements/rs/quest/QuestConsole.h"
#include "soh/Enhancements/rs/dialogue/NpcConsole.h"
#include "soh/Enhancements/rs/prefs/RegionConsole.h"
#include "soh/Enhancements/rs/text/TextConsole.h"
#include "soh/Enhancements/rs/actors/RsBoatConsole.h"
#include "soh/Enhancements/rs/actors/RsBalloonConsole.h"
#include "soh/Enhancements/rs/actors/RsNpcModelConsole.h"
#include "soh/Enhancements/rs/items/RsItemsConsole.h"
#include "soh/Enhancements/rs/trials/RsTrial.h"
#include "soh/Enhancements/rs/actors/RsFireConsole.h"
#include "soh/Enhancements/rs/ambience/RsAmbience.h"
#include "soh/Enhancements/rs/actors/RsAnimPropConsole.h"
#include "soh/Enhancements/rs/actors/RsCropFieldConsole.h"
#include "soh/Enhancements/lights/LightsConsole.h"
#include "soh/Enhancements/graph/GraphConsole.h"
#include "soh/Enhancements/rs/maps/WorldConsole.h"
#include "soh/Enhancements/rs/maps/WorldMapConsole.h"
#include "soh/Enhancements/rs/sprites/RsSpritesConsole.h"
#include "soh/Enhancements/rs/maps/RsMinimapConsole.h"
#include "soh/Enhancements/rs/dungeons/DungeonMap.h"
#include "soh/Enhancements/rs/dungeons/Dungeons.h"
#include "soh/Enhancements/rs/swim/SwimConsole.h"
#include "soh/Enhancements/rs/stairs/StairConsole.h"
#include "soh/Enhancements/rs/interactions/InteractionConsole.h"
#include "soh/Enhancements/rs/warps/WarpConsole.h"
#include "soh/Enhancements/rs/equipment/RsGearConsole.h"
#include "soh/Enhancements/rs/equipment/RsWield.h"
#include "soh/Enhancements/rs/menu/MenuConsole.h"
#include "soh/Enhancements/rs/menu/RsMenu.h"
#include "soh/Enhancements/staticbake/StaticBakeConsole.h"
#include "soh/Enhancements/debugger/ColViewerConsole.h"
#include "ImGuiProbeConsole.h"
#include "soh/Enhancements/texturemips/TextureMipsConsole.h"
#include "soh/Enhancements/distancefog/DistanceFogConsole.h"
#include "soh/Enhancements/distancefog/WorldFog.h"
#include "soh/Enhancements/camera/CameraIndoorTuning.h"
#include "AgentTest.h"
#include "soh/ActorDB.h"
#include "soh/ShipInit.hpp"
// For SaveManager::Instance, which `save` and `loadsave` drive directly. The free
// `Save_SaveFile`/`Save_LoadFile` wrappers are declared here with C++ linkage but defined
// `extern "C"`, so calling them from a .cpp asks the linker for a symbol that is not there.
#include "soh/SaveManager.h"

extern "C" {
#include <z64.h>
#include "global.h"
#include "functions.h"
#include "variables.h"
#include "macros.h"
extern PlayState* gPlayState;
void Sram_InitDebugSave(void);
// OTRGlobals.h declares these only for C (#ifndef __cplusplus); the definitions are extern "C".
float OTRGetAspectRatio(void);
uint32_t OTRGetGameRenderWidth(void);
uint32_t OTRGetGameRenderHeight(void);
// code_800EC960.c, SoH [agenttest] (sturdy-bassoon#161).
CONTROLLERBUTTONS_T AudioOcarina_GetNoteButton(u8 ocarinaBtnIndex);
s32 AudioOcarina_IsListening(void);
// z_message_PAL.c, SoH [agenttest] (sturdy-bassoon#162).
void Message_GetOcarinaStaffShown(s32* shown, s32* bufPos);
// z_kankyo.c, SoH [agenttest] (sturdy-bassoon#164).
void Environment_GetOutdoorLightPair(u8 config, u16 time, u8* from, u8* to);
u8 Environment_UsableLightConfig(EnvironmentContext* envCtx, u8 config);
// z_kankyo.c: the sun's depth for the lens flare and the pixel it is read at ("agenttest lateread trace").
extern u16 D_8011FB44;
extern s16 D_8015FD7E;
extern s16 D_8015FD80;
}
// The boat's push count, for the trace's climbing fields (sturdy-bassoon#262).
#include "soh/Enhancements/rs/actors/RsBoat.h"
#include "soh/Enhancements/rs/actors/RsSettle.h"
#include "soh/Enhancements/rs/actors/RsStandDown.h"
extern "C" {
#include "soh/Enhancements/rs/actors/RsNpcModel.h"
}

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#include <psapi.h>
#define AGENTTEST_GETPID _getpid
#else
#include <unistd.h>
#define AGENTTEST_GETPID getpid
#endif

namespace {

constexpr const char* AGENT_MODE_ENV = "SOH_AGENT_TEST";
constexpr const char* COMMAND_FILE = "agent-commands.txt";
constexpr const char* MARKER_FILE = "agent-log.txt";
constexpr uint32_t POLL_INTERVAL = 10; // game ticks between command-file polls (20 ticks = 1 s)
constexpr int32_t DEFAULT_PERF_INTERVAL = 60;
constexpr int32_t MAX_INPUT_FRAMES = 20 * 60; // one minute of injected input; command channel is blocked meanwhile
constexpr int32_t MAX_TRACE_TICKS = 400;      // 20 s of trace markers, two lines per tick
constexpr int32_t MAX_OCSTALL_MS = 2000;      // "agenttest ocstall": the longest hold it will inject
// "agenttest cutscene" bounds, both Play_Init's own. nextCutsceneIndex holds NONE when nothing is
// queued; anything from FIRST up is read as "this entry is a cutscene", and the scene layer it picks
// is SCENE_LAYER_CUTSCENE_FIRST + (index & LAYER_MAX).
constexpr int32_t CUTSCENE_INDEX_NONE = 0xFFEF;
constexpr int32_t CUTSCENE_INDEX_FIRST = 0xFFF0;
constexpr int32_t CUTSCENE_LAYER_MAX = 0xF;
// Staging scene for the auto-boot: the door spawn of Link's house. Small, loads fast, nothing scripted.
// The caller's real entrance comes through the command file afterwards.
constexpr int32_t BOOT_ENTRANCE = ENTR_LINKS_HOUSE_0_1;

// State
bool sAgentMode = false; // decided once at the console logo from SOH_AGENT_TEST; never re-checked

// Input injection: while sInputFramesLeft > 0, AgentTest_InjectPad overwrites controller 1 with
// these values, in the pad manager's own copy (sturdy-bassoon#161). Command consumption pauses until
// it finishes, so queued lines run in order.
int32_t sInputFramesLeft = 0;
int8_t sInputStickX = 0;
int8_t sInputStickY = 0;
// `walkyaw` (sturdy-bassoon#262): the stick is re-aimed every frame so Link runs toward this world yaw whatever the
// camera does, at this magnitude; off (sInputYawMag 0) for every other injection. The camera turning behind a running
// Link swung a fixed stick tens of degrees off its aim within a second.
int16_t sInputYaw = 0;
int32_t sInputYawMag = 0;
// How far an injected stick may be pushed, either stick, either axis: a real N64 stick's reach.
constexpr int32_t kInjectStickMax = 85;
// The right stick, for `look` (sturdy-bassoon#138): SoH's free look reads it, and a guard on free look
// cannot be challenged without it. Zero for every other injection.
int8_t sInputRightX = 0;
int8_t sInputRightY = 0;
CONTROLLERBUTTONS_T sInputButtons = 0;
bool sInputPressPending = false; // first injected frame also sets press.button (a fresh press)
// `agenttest hold`: buttons held on every frame the pad is read in play, under and between injections,
// until `hold none` or the next scene load. The one way to keep Z down while A is tapped and let go.
CONTROLLERBUTTONS_T sHeldButtons = 0;
// `ocarina`/`song`: the buttons for each injected frame in turn, in place of one held set. Each note is
// a run of frames with its button then a run without, so every note gets a fresh edge both in the pad
// manager and in the ocarina's own sOcarinaInputButtonPrev. Empty for every other injection.
std::vector<CONTROLLERBUTTONS_T> sInputSchedule;
size_t sScheduleNext = 0;
// `song`: the schedule index that waits for AudioOcarina_IsListening before it is played, and how many
// counted frames it may wait - the ocarina takes a moment to come out. -1 = no gate.
int32_t sListenGate = -1;
int32_t sListenWaitLeft = 0;
constexpr int32_t kListenWaitFrames = 5 * 20;
// `ocarina`/`song` frames count under vanilla pause too: that is where the play-along is.
bool sInputCountsInPause = false;
// An injection in flight whose last frame did not count (pause, transition): see InjectPad.
bool sInputSuspended = false;
// input_suspended/input_resumed, queued by InjectPad and written by OnGameStateMainStart the same frame,
// once the edges game code received are known.
std::string sEdgeMarker;
// The last pitch OnOcarinaNote reported, so the ocarina_note marker fires once per note, not per frame.
uint8_t sLastOcarinaPitch = OCARINA_PITCH_NONE;
// `agenttest kaleidoinput on`: injected frames also count while kaleido is up. Session state, cleared on
// every scene load, so a run that forgets to turn it off cannot carry it into the next test.
bool sKaleidoInput = false;
// `agenttest keepinput`: the input in flight at the next scene load survives it (sturdy-bassoon#148).
// One-shot - that load disarms it either way.
bool sKeepInput = false;
// Mid-walk button press (walk's optional [buttons] [at_frame] args): once sInputFramesLeft counts
// down to sDeferredAtFramesLeft, these buttons join sInputButtons with a fresh press edge and stay
// held for the rest of the injection. This is how a roll is driven - A must land while running.
CONTROLLERBUTTONS_T sDeferredButtons = 0;
int32_t sDeferredAtFramesLeft = 0;
bool sReady = false;             // true from the first Player update after the latest OnSceneInit
int32_t sTraceTicksLeft = 0;     // while > 0, emit a trace marker pair (pre/post) around every game tick
int32_t sOcTraceTicksLeft = 0;   // while > 0, emit an octrace marker after every game tick (sturdy-bassoon#162)
int32_t sLateReadTraceLeft = 0;  // while > 0, emit a "lateread trace" line after every game tick (sturdy-bassoon#346)
int32_t sOcStallMs = 0;          // "agenttest ocstall": hold the game thread this long, once (sturdy-bassoon#162)
int32_t sOcStallAt = 0;          // ... this many ticks into the next song playback
int32_t sOcPlaybackTicks = -1;   // ticks spent in MSGMODE_DISPLAY_SONG_PLAYED so far, -1 outside it
int32_t sPerfInterval = DEFAULT_PERF_INTERVAL;
uint32_t sTickCounter = 0;
std::streamoff sConsumedBytes = 0;
GameState* sLogoState = nullptr; // non-null only during the tick the console-logo state ran

// Game-tick CPU time: OnGameStateMainStart -> OnGameFrameUpdate brackets gameState->main(), i.e. the
// whole update + display-list build for one tick. Independent of the render FPS cap.
std::chrono::steady_clock::time_point sTickStart;
bool sTickStarted = false;
double sTickSumMs = 0.0;
double sTickMaxMs = 0.0;
uint32_t sTickSamples = 0;
int16_t sLastRoom = -1;

// Rendered-frame gaps (AgentTest_NoteFrameEnd, #253): the longest over the perf interval and how many ran late.
std::chrono::steady_clock::time_point sFrameLast;
bool sFrameHave = false;
double sFrameMaxMs = 0.0;
uint32_t sFrameLate = 0;
uint32_t sFrameGaps = 0;
// The same gaps between *rendered* frames only, split by whether the frame is the first rendered one after a game
// tick: that frame carries the tick, its depth readback and the rest of the tick-side work (tickf_*), and every
// other rendered frame only draws (restf_*). A dropped attempt is not a frame and only counts in frame_drop.
// A set of gaps over one perf interval: their sum, the longest and how many.
struct GapStat {
    double sumMs = 0.0;
    double maxMs = 0.0;
    uint32_t n = 0;

    void Add(double ms) {
        sumMs += ms;
        maxMs = std::max(maxMs, ms);
        n++;
    }
    double MeanMs() const {
        return n > 0 ? sumMs / n : 0.0;
    }
};
std::chrono::steady_clock::time_point sRenderedLast;
bool sRenderedHave = false;
bool sTickPending = false; // a tick ran since the last rendered frame
GapStat sTickf;
GapStat sRestf;
uint32_t sFrameDrops = 0;
std::chrono::steady_clock::time_point sLastPerfEmit; // int_ms: wall time between perf lines
bool sHavePerfEmit = false;

// Fast3D's render-side counters as of the previous perf marker. They are cumulative, so the
// interval's own figures are this subtracted from the current read.
Fast::PerfCounters sLastRenderCounters = {};
double sLastInterpolateMs = 0.0; // FrameInterpolation_PerfGet's total at the last perf marker (sturdy-bassoon#330)

std::string CommandPath() {
    return Ship::Context::GetPathRelativeToAppDirectory(COMMAND_FILE);
}

std::string MarkerPath() {
    return Ship::Context::GetPathRelativeToAppDirectory(MARKER_FILE);
}

bool AgentModeRequested() {
    const char* value = std::getenv(AGENT_MODE_ENV);
    return value != nullptr && std::string(value) == "1";
}

std::string Timestamp() {
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t t = system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    char out[40];
    std::snprintf(out, sizeof(out), "%s.%03d", buf, static_cast<int>(ms.count()));
    return out;
}

// The engine log alone: the sink for an event outside agent mode (sturdy-bassoon#97), and the first
// half of every marker, so one grep of logs/ reads either kind of session. No file of its own -
// spdlog already holds the log open.
void LogEvent(const std::string& text) {
    SPDLOG_INFO("[agenttest] {}", text);
}

// A marker: the engine log plus agent-log.txt, which is reopened on every call. Fine at agent-test
// volume, and the reason events outside agent mode go through LogEvent instead.
void WriteMarker(const std::string& text) {
    LogEvent(text);
    std::ofstream out(MarkerPath(), std::ios::app);
    if (out) {
        out << "[" << Timestamp() << "] [agenttest] " << text << "\n";
    }
}

std::string Hex(int32_t value) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%X", static_cast<unsigned>(value) & 0xFFFF);
    return buf;
}

// Single-line, printable rendering of whatever a command handler wrote to its output string.
std::string SingleLine(std::string text) {
    for (char& c : text) {
        if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    return text;
}

// Every live copy of one actor in the scene, newest first within its category. Call only with a scene loaded.
std::vector<Actor*> LiveCopies(int32_t actorId) {
    std::vector<Actor*> copies;
    for (const ActorListEntry& list : gPlayState->actorCtx.actorLists) {
        for (Actor* actor = list.head; actor != nullptr; actor = actor->next) {
            if (actor->id == actorId && actor->update != nullptr) {
                copies.push_back(actor);
            }
        }
    }
    return copies;
}

bool InNormalPlay() {
    return gPlayState != nullptr && gSaveContext.gameMode == GAMEMODE_NORMAL;
}

// Mirrors Warping.cpp's boot-to-warp-point path and Select_LoadGame: a fresh debug save, straight into Play_Init.
void BootToPlay(GameState* logoState) {
    WriteMarker("boot_to_play entrance=" + Hex(BOOT_ENTRANCE));

    gSaveContext.gameMode = GAMEMODE_NORMAL;
    gSaveContext.fileNum = 0xFF; // debug save
    Sram_InitDebugSave();
    gSaveContext.magicFillTarget = gSaveContext.magic;
    gSaveContext.magic = 0;
    gSaveContext.magicCapacity = 0;
    gSaveContext.magicLevel = gSaveContext.magic;
    GameInteractor_ExecuteOnLoadGame(gSaveContext.fileNum);

    gSaveContext.sceneLayer = 0;
    gSaveContext.cutsceneIndex = 0;
    gSaveContext.linkAge = LINK_AGE_ADULT;
    gSaveContext.nightFlag = 0;
    gSaveContext.skyboxTime = gSaveContext.dayTime = 0x8000;

    for (int buttonIndex = 0; buttonIndex < ARRAY_COUNT(gSaveContext.buttonStatus); buttonIndex++) {
        gSaveContext.buttonStatus[buttonIndex] = BTN_ENABLED;
    }
    gSaveContext.forceRisingButtonAlphas = 0;
    gSaveContext.nextHudVisibilityMode = 0;
    gSaveContext.hudVisibilityMode = 0;
    gSaveContext.hudVisibilityModeTimer = 0;
    Audio_QueueSeqCmd(SEQ_PLAYER_BGM_MAIN << 24 | NA_BGM_STOP);

    gSaveContext.entranceIndex = BOOT_ENTRANCE;
    gSaveContext.respawnFlag = 0;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex = ENTR_LOAD_OPENING;
    gSaveContext.seqId = (u8)NA_BGM_DISABLED;
    gSaveContext.natureAmbienceId = 0xFF;
    gSaveContext.showTitleCard = true;
    gWeatherMode = 0;

    logoState->running = false;
    SET_NEXT_GAMESTATE(logoState, Play_Init, PlayState);
}

// Runs every newline-terminated line appended to the command file since the last poll. Stops early
// when a command changes the game state underneath us (scene transition, quit) so the remaining
// lines run once the next scene is ready.
void ConsumeCommands() {
    const std::string path = CommandPath();
    std::error_code ec;
    const auto size = static_cast<std::streamoff>(std::filesystem::file_size(path, ec));
    if (ec) {
        return;
    }
    if (size < sConsumedBytes) {
        sConsumedBytes = 0; // file was truncated or replaced; start over
    }
    if (size == sConsumedBytes) {
        return;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return;
    }
    in.seekg(sConsumedBytes);

    std::string line;
    while (std::getline(in, line)) {
        const std::streamoff lineEnd =
            in.tellg() == std::streampos(-1) ? size : static_cast<std::streamoff>(in.tellg());
        const bool firstLineOfFile = sConsumedBytes == 0;
        sConsumedBytes = lineEnd;

        if (firstLineOfFile && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3); // UTF-8 BOM from PowerShell's -Encoding utf8
        }
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }

        std::string output;
        int32_t rc;
        auto console = Ship::Context::GetRawInstance()->GetConsole();
        // Console::Run returns 0 for an unknown command as well as for success; tell them apart here.
        if (!console->HasCommand(line.substr(0, line.find(' ')))) {
            rc = -1;
            output = "unknown command";
        } else {
            rc = console->Run(line, &output);
        }
        WriteMarker("cmd " + line + " rc=" + std::to_string(rc) + " out=" + SingleLine(output));

        if (!InNormalPlay() || !sReady || gPlayState->transitionTrigger != TRANS_TRIGGER_OFF || sInputFramesLeft > 0) {
            break;
        }
    }
}

// Per-cell static-collision list lengths (sturdy-bassoon#26). The subdivision grid is uniform but
// scene content is not: a settlement drops hundreds of polys into one or two cells, and every
// query landing there walks that cell's lists linearly - so the scene-wide nodes= total can look
// healthy while the worst cell is pathological. Computed once per scene load (the static lookup is
// immutable after BgCheck_Allocate builds it) and carried on every perf line alongside nodes=.
constexpr uint32_t AGENT_SS_NULL = 0xFFFFFFFF; // z_bgcheck.c's SS_NULL (widened by sturdy-bassoon#22),
                                               // which is file-local there
int16_t sCellStatsScene = -1; // sceneNum the cached stats were computed for
uint32_t sCellMax = 0;        // longest per-cell node count, floor+wall+ceiling lists summed
uint32_t sCellP95 = 0;        // 95th percentile over occupied cells (empty cells cost queries nothing)
uint32_t sCellsOccupied = 0;
uint32_t sCellsTotal = 0;
Vec3f sCellMaxAt = {};   // centre of the worst cell, for `benchspawn` to report
Vec3f sCellMaxSize = {}; // every cell's size

uint32_t CellListLength(const CollisionContext& colCtx, uint32_t head) {
    uint32_t n = 0;
    uint32_t idx = head;
    // Bounded by the pool's used-node count so a corrupt list terminates instead of hanging.
    while (idx != AGENT_SS_NULL && n <= colCtx.polyNodes.count) {
        n++;
        idx = colCtx.polyNodes.tbl[idx].next;
    }
    return n;
}

void RefreshCellStats() {
    const CollisionContext& colCtx = gPlayState->colCtx;
    const uint32_t total = static_cast<uint32_t>(colCtx.subdivAmount.x) *
                           static_cast<uint32_t>(colCtx.subdivAmount.y) *
                           static_cast<uint32_t>(colCtx.subdivAmount.z);
    std::vector<uint32_t> occupied;
    occupied.reserve(total);
    uint32_t maxLen = 0;
    for (uint32_t i = 0; i < total; i++) {
        const StaticLookup& cell = colCtx.lookupTbl[i];
        const uint32_t n = CellListLength(colCtx, cell.floor.head) + CellListLength(colCtx, cell.wall.head) +
                           CellListLength(colCtx, cell.ceiling.head);
        if (n == 0) {
            continue;
        }
        occupied.push_back(n);
        if (n > maxLen) {
            // The cell index is laid out as BgCheck_GetStaticLookup builds it: x + y*ax + z*ax*ay.
            const uint32_t ax = static_cast<uint32_t>(colCtx.subdivAmount.x);
            const uint32_t ay = static_cast<uint32_t>(colCtx.subdivAmount.y);
            sCellMaxAt.x = colCtx.minBounds.x + ((i % ax) + 0.5f) * colCtx.subdivLength.x;
            sCellMaxAt.y = colCtx.minBounds.y + (((i / ax) % ay) + 0.5f) * colCtx.subdivLength.y;
            sCellMaxAt.z = colCtx.minBounds.z + ((i / (ax * ay)) + 0.5f) * colCtx.subdivLength.z;
            maxLen = n;
        }
    }
    std::sort(occupied.begin(), occupied.end());
    sCellMax = maxLen;
    sCellMaxSize = colCtx.subdivLength;
    // Index of the ceil(0.95 * n)-th smallest value, i.e. at least 95% of occupied cells are at
    // or under this length.
    sCellP95 = occupied.empty() ? 0 : occupied[(occupied.size() * 95 + 99) / 100 - 1];
    sCellsOccupied = static_cast<uint32_t>(occupied.size());
    sCellsTotal = total;
}

// Resident actors, summed over the twelve actor categories. This deliberately does not read
// actorCtx.total, which was a u8 and wrapped past 255 (sturdy-bassoon#45 has since widened it to
// s32, so the two now agree - the same Actor_AddToCategory/Actor_RemoveFromCategory pair maintains
// both). Summing the s32 list lengths keeps the field honest without depending on that fix.
// Density experiments (sturdy-bassoon#6) need every figure to carry the actor count it was
// measured at, so this rides the perf line.
uint32_t ResidentActors() {
    uint32_t n = 0;
    for (size_t i = 0; i < ARRAY_COUNT(gPlayState->actorCtx.actorLists); i++) {
        n += static_cast<uint32_t>(gPlayState->actorCtx.actorLists[i].length);
    }
    return n;
}

// Resident (working set) memory in MB, or -1 where unsupported.
double ResidentMemoryMb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return -1.0;
}

// The perf marker's text, built by appending one group of fields at a time. Each group is one Add call in
// EmitPerf, after the groups before it: fields are only ever appended, never inserted, so a parser written
// against an older line keeps working. Past the buffer the line is cut short rather than overrun.
struct PerfLine {
    char buf[4096];
    int len = 0;

    // printf-style append. The `...` makes this a C variadic function: the extra arguments are reached
    // through a va_list, which vsnprintf takes in place of snprintf's own trailing arguments.
    void Add(const char* fmt, ...) {
        if (len >= static_cast<int>(sizeof(buf)) - 1) {
            return;
        }
        va_list args;
        va_start(args, fmt);
        const int n = std::vsnprintf(buf + len, sizeof(buf) - len, fmt, args);
        va_end(args);
        if (n > 0) {
            len = std::min(len + n, static_cast<int>(sizeof(buf)) - 1);
        }
    }
};

// fps/ms are ImGui's rolling render framerate - capped by the FPS setting, so they only show
// trouble once it is already bad. tick_ms is the game tick's CPU time over this interval (avg and
// max): the number that moves with actor count and collision density. Add experiment-specific
// fields here (e.g. BgCheck timers) rather than inventing a second channel: one more line.Add
// after the last group, and a line for each new field in AGENT_TEST_LOOP.md's field table.
void EmitPerf() {
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    const float fps = ImGui::GetIO().Framerate;
    const float ms = fps > 0.0f ? 1000.0f / fps : 0.0f;
    const double tickAvg = sTickSamples > 0 ? sTickSumMs / sTickSamples : 0.0;
    // Static-collision node table occupancy: how many SSNodes this scene's lookup build consumed
    // out of the budget BgCheck_Allocate derived. The measurement behind the node ceiling work
    // (sturdy-bassoon#22); fixed for the life of a scene load, so any perf line carries it.
    const SSNodeList& nodes = gPlayState->colCtx.polyNodes;
    // Same lifetime as nodes=: fixed once the lookup is built, so refresh only on a scene change.
    // A same-scene reload rebuilds an identical table, so keying on sceneNum is enough.
    if (sCellStatsScene != gPlayState->sceneNum) {
        RefreshCellStats();
        sCellStatsScene = gPlayState->sceneNum;
    }

    // Zelda heap free/total, in KB. This is what BgCheck's tables actually compete with: Play_Init
    // carves them out of the two-headed arena first and then hands the *entire* remainder to
    // ZeldaArena_Init (z_play.c), so THA_GetSize is 0 from then on and there is no "arena
    // headroom" to read. Growing collision does not hit an arena wall - it shrinks the heap that
    // actors and objects allocate from, which is the number worth watching.
    u32 heapMaxFree;
    u32 heapFree;
    u32 heapAlloc;
    ZeldaArena_GetSizes(&heapMaxFree, &heapFree, &heapAlloc);
    // fog= is the live fog band / far clip (whether scene-driven or overridden by "agenttest fog"),
    // cap= the fps target the render loop is actually holding to - GetInterpolationFPS applies the
    // vsync and MatchRefreshRate clamps, so a fps reading only counts as uncapped when cap= (and
    // the display class) sit well above it. Both exist so a perf line carries the config it was
    // measured under instead of relying on the run README remembering it (sturdy-bassoon#33).
    // bld= is the build tier the exe was compiled at: "dbg" (/Od, asserts live) or "rel" (/O2,
    // NDEBUG). The two tiers are not comparable at all - Release is the only honest timing build -
    // so the tier rides on the line for the same reason cap= does (sturdy-bassoon#40).
#ifdef NDEBUG
    const char* const buildTier = "rel";
#else
    const char* const buildTier = "dbg";
#endif
    // Render-side counters from the Fast3D interpreter (libultraship, sturdy-bassoon#40). Nothing
    // else here measures submission: ms= is 1000/ImGui's framerate and stops moving at the fps
    // cap, and tick_ms= ends before the display list is walked.
    //
    // sub_ms is the mean wall time one *rendered* frame spent inside Interpreter::Run - the
    // display-list walk plus every draw it submits. The mean is over rendered frames, of which a
    // game tick produces several (RunCommands loops InterpolationFPS/20 times over the same
    // display list), so it is not a per-tick figure and does not sum with tick_ms.
    //
    // draws=/tris=/flushes= describe the last completed rendered frame rather than an interval
    // mean, which keeps tris= directly comparable to a scene's known triangle count. draws=
    // counts the flushes that actually issued geometry (one DrawTriangles each, so: GPU draw
    // calls); flushes= counts every Flush(), so the gap between the two is state-change churn
    // that submitted nothing. Which of tris= and draws= dominates sub_ms is the question that
    // decides whether geometry caching or batching is the useful lever.
    //
    // draws_baked=/tris_baked= are the subset of that frame's draws which replayed a pre-recorded
    // static mesh instead of walking a display list (sturdy-bassoon#40, #142; zero while the bake is
    // off - it is on by default since #153, SOH_STATIC_BAKE=0 starts it off, `staticbake on|off`
    // flips it). tris_baked is *not* included in tris: baked geometry never reaches GfxSpTri1, so it
    // is neither CPU-culled nor counted there, which is exactly why turning the bake on makes tris=
    // fall for a scene that is drawing strictly more than before.
    //
    // texcache= is the texture cache's occupancy against its cap, tex_evict= and tex_upload= the
    // least-recently-used evictions and the cache misses over this interval, and tex_used= the
    // distinct entries the last completed frame bound (sturdy-bassoon#141). Past the cap the cache
    // re-uploads instead of failing, so without these a frame bound by re-uploads reads like any
    // other draw cost. texcache= falls only when entries are cleared or deleted, and a scene change
    // clears only with alt assets on, so it climbs across a session; tex_used= is the per-frame
    // figure that must fit.
    const Fast::PerfCounters render = Fast::PerfCountersGet();
    const uint64_t renderFrames = render.frames - sLastRenderCounters.frames;
    const double subMs = renderFrames > 0 ? (render.interpMs - sLastRenderCounters.interpMs) / renderFrames : 0.0;
    const uint64_t texEvictions = render.texEvictions - sLastRenderCounters.texEvictions;
    const uint64_t texUploads = render.texUploads - sLastRenderCounters.texUploads;
    // The frame account: where a rendered frame's time goes outside sub_ms and fi_ms. Fast3D's frame-detail
    // counters (Fast::gPerfFrameDetail, switched on with agent mode) are totals, so each field is this
    // interval's difference over its own count. Per rendered frame: ui_ms (the ImGui layer) and endf_ms
    // (the whole of Interpreter::EndFrame: the backend flush, the limiter, Present, the frame-latency wait).
    // Per present: wait_ms (the limiter's sleep and spin plus the latency wait), latw_ms (the latency wait
    // alone) and present_ms (the Present call). Per game tick: rb_ms (the depth readback call: a wait for the GPU,
    // or with the late readback only its issue and collect) and rb_n (readback calls). gpu_ms is per GPU-timed frame
    // (DX11 only), gpu_skip the frames left untimed.
    // Two small helpers. A lambda is an inline function; `[&]` lets it read the locals around it (renderFrames,
    // presents) by reference.
    const auto perFrame = [&](double now, double was) { return renderFrames > 0 ? (now - was) / renderFrames : 0.0; };
    const uint64_t presents = render.presents - sLastRenderCounters.presents;
    const auto perPresent = [&](double now, double was) { return presents > 0 ? (now - was) / presents : 0.0; };
    const double uiMs = perFrame(render.uiMs, sLastRenderCounters.uiMs);
    const double endfMs = perFrame(render.endFrameMs, sLastRenderCounters.endFrameMs);
    const double waitMs = perPresent(render.waitMs, sLastRenderCounters.waitMs);
    const double latwMs = perPresent(render.latWaitMs, sLastRenderCounters.latWaitMs);
    const double presentMs = perPresent(render.presentMs, sLastRenderCounters.presentMs);
    const uint64_t readbacks = render.readbacks - sLastRenderCounters.readbacks;
    const double rbMs = sTickSamples > 0 ? (render.readbackMs - sLastRenderCounters.readbackMs) / sTickSamples : 0.0;
    const double rbN = sTickSamples > 0 ? static_cast<double>(readbacks) / sTickSamples : 0.0;
    const uint64_t rbNotReady = render.readbacksNotReady - sLastRenderCounters.readbacksNotReady;
    const uint64_t gpuN = render.gpuFrames - sLastRenderCounters.gpuFrames;
    const uint64_t gpuSkip = render.gpuSkipped - sLastRenderCounters.gpuSkipped;
    const double gpuMs = gpuN > 0 ? (render.gpuMs - sLastRenderCounters.gpuMs) / gpuN : 0.0;
    // The two maxima are gauges, not totals: read them, then zero them for the next interval.
    Fast::gPerfCounters.readbackMaxMs = 0.0;
    Fast::gPerfCounters.gpuMaxMs = 0.0;
    // int_ms: the interval's own mean frame time, wall time since the last perf line over the rendered frames in
    // it. ms= is ImGui's 60-frame snapshot; int_ms is the figure the per-frame means above add up towards.
    const auto emitNow = std::chrono::steady_clock::now();
    const double intMs = (sHavePerfEmit && renderFrames > 0)
                             ? std::chrono::duration<double, std::milli>(emitNow - sLastPerfEmit).count() / renderFrames
                             : 0.0;
    sLastPerfEmit = emitNow;
    sHavePerfEmit = true;
    sLastRenderCounters = render;
    // fi_ms: the mean wall time a rendered frame spent in FrameInterpolation_Interpolate, building its matrix
    // replacements (sturdy-bassoon#330). It runs before Interpreter::Run, so sub_ms does not hold it; the mean is
    // over the same rendered frames as sub_ms, of which a tick's last draws its own matrices and pays nothing.
    double interpolateMs = 0.0;
    uint64_t interpolateCalls = 0;
    FrameInterpolation_PerfGet(&interpolateMs, &interpolateCalls);
    const double fiMs = renderFrames > 0 ? (interpolateMs - sLastInterpolateMs) / renderFrames : 0.0;
    sLastInterpolateMs = interpolateMs;

    // actors= is the resident actor count and act_near=/act_mid=/act_far= is how the distance-tier
    // prototype classified them on the last completed frame (all zero while it is off). The actor
    // axis of sturdy-bassoon#6 Exp 2: a tick_ms figure without the actor count it was taken at is
    // not evidence of anything.
    uint32_t tierNear = 0;
    uint32_t tierMid = 0;
    uint32_t tierFar = 0;
    ActorTiers_GetCounts(&tierNear, &tierMid, &tierFar);

    // colchk_at/ac/oc = the worst single-frame occupancy of the three collider subscription lists
    // over this interval, against their fixed caps, and colchk_rej = how many subscriptions were
    // refused because a list was full (sturdy-bassoon#49). This is a *correctness* headroom, not a
    // performance one: a refused collider is absent from the next tick's collision resolution, so
    // its hits, hurts and bumps silently do not happen. peak == max on any line means colliders
    // were being dropped somewhere in the interval; colchk_rej says how many. The caps ride on the
    // line rather than living only in a doc because they are plain constants that content pressure
    // may eventually raise, and an old line has to stay readable after that.
    CollisionCheckDiagWindow colChk{};
    CollisionCheck_DiagTakeWindow(&colChk);

    // dynapoly= is the worst BgActor-slot occupancy of the interval against BG_ACTOR_MAX, and
    // dynapoly_rej= how many registrations DynaPoly_SetBgActor refused (sturdy-bassoon#55).
    // Correctness headroom like colchk: a refused actor exists and draws but has no moving
    // collision, and pre-#55 its bgId aliased the scene's static collision. Occupancy persists
    // across frames (slots free only when DynaPoly_Setup collects a deleted actor), so
    // peak==current in steady state.
    DynaPolyDiagWindow dynaPoly{};
    DynaPoly_DiagTakeWindow(&gPlayState->colCtx, &dynaPoly);

    // wfog= the world-unit fog band this frame draws (sturdy-bassoon#167), start/end in world units, or off
    // for vanilla fog - the scene's own rows or "agenttest fog world"; fog= keeps the vanilla fields.
    char worldFog[24] = "off";
    int16_t worldStart = 0;
    int16_t worldEnd = 0;
    if (WorldFog_Live(&worldStart, &worldEnd)) {
        std::snprintf(worldFog, sizeof(worldFog), "%d/%d", worldStart, worldEnd);
    }

    PerfLine line;
    line.Add("perf fps=%.1f ms=%.2f sub_ms=%.2f draws=%llu tris=%llu flushes=%llu draws_baked=%llu "
             "tris_baked=%llu tick_ms=%.2f "
             "tick_max_ms=%.2f mem_mb=%.0f actors=%u act_near=%u act_mid=%u act_far=%u nodes=%u/%u "
             "cell_max=%u cell_p95=%u cells=%u/%u heap_kb=%u/%u colchk_at=%d/%d colchk_ac=%d/%d "
             "colchk_oc=%d/%d colchk_rej=%u/%u/%u dynapoly=%d/%d dynapoly_rej=%u fog=%d/%d wfog=%s cap=%u bld=%s "
             "scene=%s frame=%u texcache=%llu/%llu tex_evict=%llu tex_upload=%llu tex_used=%llu "
             "frame_max_ms=%.2f frame_late=%u frame_gaps=%u fi_ms=%.2f",
             fps, ms, subMs, (unsigned long long)render.lastDraws, (unsigned long long)render.lastTris,
             (unsigned long long)render.lastFlushes, (unsigned long long)render.lastDrawsBaked,
             (unsigned long long)render.lastTrisBaked, tickAvg, sTickMaxMs, ResidentMemoryMb(), ResidentActors(),
             tierNear, tierMid, tierFar, nodes.count,
             nodes.max, sCellMax, sCellP95, sCellsOccupied, sCellsTotal, heapFree / 1024,
             (heapFree + heapAlloc) / 1024, colChk.peakAT, COLLISION_CHECK_AT_MAX, colChk.peakAC,
             CollisionCheck_GetACCap(), colChk.peakOC, COLLISION_CHECK_OC_MAX, colChk.rejectedAT,
             colChk.rejectedAC, colChk.rejectedOC, dynaPoly.peak, BG_ACTOR_MAX, dynaPoly.rejected,
             gPlayState->lightCtx.fogNear, gPlayState->lightCtx.fogFar, worldFog,
             OTRGlobals::Instance->GetInterpolationFPS(), buildTier, Hex(gPlayState->sceneNum).c_str(),
             gPlayState->state.frames, (unsigned long long)render.texCacheSize,
             (unsigned long long)render.texCacheMax, (unsigned long long)texEvictions,
             (unsigned long long)texUploads, (unsigned long long)render.lastTexEntriesUsed, sFrameMaxMs,
             sFrameLate, sFrameGaps, fiMs);
    // The frame account (above), the tick-carrying frame against the rest (AgentTest_NoteFrameEnd), and finer
    // copies of three older fields: sub3_ms and fi3_ms to three places, tick3_ms to four.
    line.Add(" tickf_ms=%.3f tickf_max_ms=%.2f tickf_n=%u restf_ms=%.3f restf_max_ms=%.2f restf_n=%u frame_drop=%u "
             "ui_ms=%.3f endf_ms=%.3f wait_ms=%.3f latw_ms=%.3f present_ms=%.3f rb_ms=%.3f rb_max_ms=%.3f rb_n=%.2f "
             "gpu_ms=%.3f gpu_max_ms=%.3f gpu_n=%llu gpu_skip=%llu sub3_ms=%.3f fi3_ms=%.3f int_ms=%.3f tick3_ms=%.4f",
             sTickf.MeanMs(), sTickf.maxMs, sTickf.n, sRestf.MeanMs(), sRestf.maxMs, sRestf.n, sFrameDrops, uiMs, endfMs, waitMs, latwMs, presentMs, rbMs, render.readbackMaxMs,
             rbN, gpuMs, render.gpuMaxMs, (unsigned long long)gpuN, (unsigned long long)gpuSkip, subMs, fiMs, intMs,
             tickAvg);
    // The late depth readback (agenttest lateread): rb_late=1 while it is on, and rb_nr= how many of the interval's
    // readback calls found the previous read still on the GPU and answered from an older one. A tick is 50 ms, so
    // anything above 0 means the GPU is far behind.
    line.Add(" rb_nr=%llu rb_late=%d", (unsigned long long)rbNotReady, Fast::gLateDepthReadback ? 1 : 0);
    // The idle per-tick savings (agenttest tickup): tickup= the memo, cosmetics, hooks, dlist, npc and model switches
    // as six digits, then over the interval the display-list and custom-model lookups that had to be made, the
    // cosmetics sweeps and the hook cleanup passes. On and idle, the last three read 0.
    {
        static uint64_t sFills = 0;
        static uint64_t sSweeps = 0;
        static uint64_t sPasses = 0;
        line.Add(" tickup=%d%d%d%d%d%d tu_fill=%llu tu_sweep=%llu tu_hookpass=%llu", gLinkLookupMemo ? 1 : 0,
                 gCosmeticsSkipIdleSweep ? 1 : 0, GameInteractor::skipIdleHookCleanup ? 1 : 0, gDrawLookupMemo ? 1 : 0,
                 gRsNpcHoldTables, gRsNpcHoldModel,
                 (unsigned long long)(gLinkLookupStats.fills - sFills),
                 (unsigned long long)(gCosmeticsSweeps - sSweeps),
                 (unsigned long long)(GameInteractor::hookCleanupPasses - sPasses));
        sFills = gLinkLookupStats.fills;
        sSweeps = gCosmeticsSweeps;
        sPasses = GameInteractor::hookCleanupPasses;
    }
    // The settled floor check (agenttest settle): its mode, 1 on, and the updates of the tick just run that skipped it
    // and that ran it.
    {
        RsSettleStats settle;
        RsSettle_GetStats(gPlayState, &settle);
        line.Add(" settle=%d settle_skip=%u settle_full=%u", gRsSettleMode, settle.skips, settle.full);
    }
    // The far-actor stand-down (agenttest standdown): 1 on, and of the tick just run the updates that returned at once
    // and the colliders kept off the OC list.
    {
        RsStandDownStats standDown;
        RsStandDown_GetStats(gPlayState, &standDown);
        line.Add(" standdown=%d sd_stood=%u sd_offlist=%u", gRsStandDown, standDown.stood, standDown.offList);
    }
    // The interpolation recording (agenttest firec): 0 the tree, 1 the flat arrays, 2 both, compared; and
    // what the last tick recorded.
    {
        FrameInterpolationRecordStats record;
        FrameInterpolation_GetRecordStats(&record);
        line.Add(" firec=%d fr_ops=%u fr_ch=%u", (int)record.mode, record.ops, record.children);
    }
    // Limb NPCs' matrices left out of the arena (agenttest rsnpc mtx): 1 on, 0 off, 2 also checked; and the bodies the
    // last tick drew.
    {
        FrameInterpolationPaletteStats npcs;
        FrameInterpolation_GetPaletteStats(&npcs);
        line.Add(" npcmtx=%d npc_bodies=%u", gRsNpcMtx, npcs.runs);
    }
    WriteMarker(line.buf);
    sTickf = {};
    sRestf = {};
    sFrameDrops = 0;
    sFrameMaxMs = 0.0;
    sFrameLate = 0;
    sFrameGaps = 0;
    sTickSumMs = 0.0;
    sTickMaxMs = 0.0;
    sTickSamples = 0;
}

// One line of everything relevant to "where is Link and why": position, the engine's previous-position
// anchor, velocity, background-check state, Player state machines, anim-driven-movement flags, whether a
// scene transition is pending, and the void-out respawn point. Taken before ("pre") and after ("post")
// each game tick while a trace is active, so a position change can be pinned to the half-frame it
// happened in.
void EmitTrace(const char* phase) {
    if (!InNormalPlay()) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    Camera* camera = GET_ACTIVE_CAM(gPlayState);
    CameraFrameDiag cd;
    Camera_GetFrameDiag(&cd);
    char buf[1536];
    // lbox= is the letterbox: current bar size / animation target, per tick - the readout for
    // the hold-off before camera-requested bars start (sturdy-bassoon#42).
    std::snprintf(buf, sizeof(buf),
                  "trace %s frame=%u lbox=%u/%u pos=%.2f,%.2f,%.2f prev=%.2f,%.2f,%.2f velY=%.2f lin=%.2f bg=0x%X "
                  "floorH=%.1f yoff=%.2f sf1=0x%X sf2=0x%X sf3=0x%X anim=0x%X trans=%d rdown=%.1f,%.1f,%.1f rdent=%s "
                  "cam_at=%.1f,%.1f,%.1f cam_eye=%.1f,%.1f,%.1f cam_dist=%.1f cam_setting=%d cam_mode=%d "
                  "cf=%u cbr=%d cpitch=%d/%d cslope=%d/%d cswing=%d/%d ccol=%d cidle=%d cceil=%d ceyey=%.1f/%.1f "
                  "cceily=%.1f ccorner=%.1f chold=%.1f caty=%.1f cdrop=%.1f/%.1f ch=%.1f crel=%.1f",
                  phase, gPlayState->state.frames, ShrinkWindow_GetCurrentVal(), ShrinkWindow_GetVal(),
                  player->actor.world.pos.x, player->actor.world.pos.y,
                  player->actor.world.pos.z, player->actor.prevPos.x, player->actor.prevPos.y,
                  player->actor.prevPos.z, player->actor.velocity.y, player->linearVelocity,
                  static_cast<unsigned>(player->actor.bgCheckFlags), player->actor.floorHeight,
                  player->actor.shape.yOffset * player->actor.scale.y,
                  static_cast<unsigned>(player->stateFlags1), static_cast<unsigned>(player->stateFlags2),
                  static_cast<unsigned>(player->stateFlags3),
                  static_cast<unsigned>(player->skelAnime.movementFlags), gPlayState->transitionTrigger,
                  gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.x, gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.y,
                  gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.z,
                  Hex(gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex).c_str(), camera->at.x, camera->at.y,
                  camera->at.z, camera->eye.x, camera->eye.y, camera->eye.z, camera->dist, camera->setting,
                  camera->mode, cd.valid ? cd.frame : 0u, cd.branch, cd.pitchIn, cd.pitchOut, cd.slopeRaw,
                  cd.slopeAdj, cd.swingTimer, cd.swingActive, cd.colCase, cd.idleBgHit, cd.ceilState, cd.eyeYPre,
                  cd.eyeYPost, cd.ceilY, cd.ceilOverWallY, cd.ceilHold, cd.atY, cd.dropNear, cd.dropFar, cd.height,
                  cd.eyeHeld);
    // The slope probe's last reading (sturdy-bassoon#223), appended so the fields above keep their order.
    size_t used = std::strlen(buf);
    used += std::snprintf(buf + used, sizeof(buf) - used, " cprobe=yaw:%d,oy:%.1f,line:%d@%.1f", cd.probeYaw,
                          cd.probeOriginY, cd.probeLinePoly, cd.probeLineDist);
    // The animation's frame, the feet's height and the waist as last drawn (sturdy-bassoon#262: where a climb plants
    // a foot, and whether the body jumps as it ends), and the feet across (x,z, left then right).
    used += std::snprintf(buf + used, sizeof(buf) - used,
                          " anf=%.1f feet=%.1f,%.1f waist=%.1f,%.1f,%.1f feetxz=%.1f,%.1f,%.1f,%.1f head=%.1f,%.1f,%.1f",
                          player->skelAnime.curFrame, player->actor.shape.feetPos[FOOT_LEFT].y,
                          player->actor.shape.feetPos[FOOT_RIGHT].y, player->bodyPartsPos[PLAYER_BODYPART_WAIST].x,
                          player->bodyPartsPos[PLAYER_BODYPART_WAIST].y, player->bodyPartsPos[PLAYER_BODYPART_WAIST].z,
                          player->actor.shape.feetPos[FOOT_LEFT].x, player->actor.shape.feetPos[FOOT_LEFT].z,
                          player->actor.shape.feetPos[FOOT_RIGHT].x, player->actor.shape.feetPos[FOOT_RIGHT].z,
                          player->bodyPartsPos[PLAYER_BODYPART_HEAD].x, player->bodyPartsPos[PLAYER_BODYPART_HEAD].y,
                          player->bodyPartsPos[PLAYER_BODYPART_HEAD].z);
    for (int i = 0; i < 2 && used < sizeof(buf); i++) {
        const CamProbePointDiag& p = cd.probe[i];
        used += std::snprintf(buf + used, sizeof(buf) - used, " %s=%.1f,%.1f,f:%.1f#%d,v:%d#%d@%.1f",
                              i == 0 ? "near" : "far", p.x, p.z, p.floorRaw, p.floorPoly, p.verdict, p.reachPoly,
                              p.reachY);
    }
    // Climbing (sturdy-bassoon#262): Link's facing, the touched wall's yaw and lean (its normal's y: Player climbs
    // none leaning past 600), Player's ledge climb (type/delay timer/height to the ledge), and the first boat's own
    // count of a push into its hull (ticks/hands-on).
    s32 railPush = -1;
    s32 railHands = -1;
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_BG].head; a != nullptr; a = a->next) {
        if (a->id == ACTOR_RS_BOAT && a->update != nullptr) {
            railPush = reinterpret_cast<RsBoat*>(a)->railPush;
            railHands = reinterpret_cast<RsBoat*>(a)->railPushHands;
            break;
        }
    }
    used = std::strlen(buf);
    used += std::snprintf(buf + used, sizeof(buf) - used, " rot=%d wyaw=%d wny=%d ledge=%d/%d/%.1f push=%d/%d",
                          player->actor.shape.rot.y, player->actor.wallYaw,
                          player->actor.wallPoly != nullptr ? player->actor.wallPoly->normal.y : 0,
                          player->ledgeClimbType, player->ledgeClimbDelayTimer, player->yDistToLedge, railPush,
                          railHands);
    // The HUD (sturdy-bassoon#270): its visibility mode and the minimap's alpha, per tick - what fades the minimap
    // when a vehicle's controls are let go.
    std::snprintf(buf + used, sizeof(buf) - used, " hud=%d mma=%d", (int)gSaveContext.hudVisibilityMode,
                  (int)gPlayState->interfaceCtx.minimapAlpha);
    WriteMarker(buf);
}

// What the depth readback decided, per tick ("agenttest lateread trace"): the sun's pixel and the depth read there
// (0xFFFC is open sky, so the flare shows), the flare's strength after this tick's draw (envCtx.unk_88, which eases
// toward 0 or full by at most 0.05 a ring, ten rings a tick), and each glow light's drawGlow in light-list order.
// From OnGameFrameUpdate, after the tick's draw: sun_depth= and glows= are what that draw used, read by the end of the
// previous tick (graph.c's callback). sun_px= and asked= look ahead to this tick's own read, which runs after this
// line: sun_px= is where this draw put the sun, the pixel it samples, and asked= has a 1 for each glow on screen now,
// which Lights_GlowCheck samples (an off-screen glow is not asked and reads hidden). Its answer is the next line's
// glows=.
void EmitLateReadTrace() {
    char glows[33];
    char asked[33];
    int32_t n = 0;
    for (LightNode* node = gPlayState->lightCtx.listHead; node != nullptr; node = node->next) {
        if (node->info->type != LIGHT_POINT_GLOW) {
            continue;
        }
        if (n < 32) {
            const LightPoint& point = node->info->params.point;
            // Lights_GlowCheckPrepare's on-screen test, with the same matrices its call this tick will use.
            Vec3f pos = { static_cast<f32>(point.x), static_cast<f32>(point.y), static_cast<f32>(point.z) };
            Vec3f proj;
            f32 w = 0.0f;
            Actor_ProjectPos(gPlayState, &pos, &proj, &w);
            const f32 y = proj.y * w * 120 + 120;
            const u32 shrink = ShrinkWindow_GetCurrentVal();
            glows[n] = point.drawGlow ? '1' : '0';
            asked[n] = (proj.z > 1.0f && y >= shrink && y <= SCREEN_HEIGHT - shrink) ? '1' : '0';
        }
        n++;
    }
    glows[std::min<int32_t>(n, 32)] = '\0';
    asked[std::min<int32_t>(n, 32)] = '\0';
    char buf[240];
    std::snprintf(
        buf, sizeof(buf),
        "lateread trace frame=%u late=%d cam_yaw=%d sun_px=%d,%d sun_depth=0x%04X flare=%.2f glows=%s asked=%s",
        gPlayState->state.frames, Fast::gLateDepthReadback ? 1 : 0, Camera_GetCamDirYaw(GET_ACTIVE_CAM(gPlayState)),
        D_8015FD7E, D_8015FD80, D_8011FB44, gPlayState->envCtx.unk_88, n > 0 ? glows : "-", n > 0 ? asked : "-");
    WriteMarker(buf);
}

// One line of the ocarina's state per tick, for timing a song's playback against its effect
// (sturdy-bassoon#162). It runs from OnGameFrameUpdate: after the tick's draw, which is where
// Message_DrawMain copies notes onto the staff, and before graph.c's Audio_Update advances the
// playback staff - so pb= is the staff the draw just read and shown=/buf= are what it made of it.
void EmitOcTrace() {
    const MessageContext& msg = gPlayState->msgCtx;
    const OcarinaStaff* pb = AudioOcarina_GetPlaybackStaff();
    s32 shown = 0;
    s32 bufPos = 0;
    Message_GetOcarinaStaffShown(&shown, &bufPos);
    // The song effect actor Message_DrawMain spawns (sOcarinaEffectActorIds), if one is alive.
    int32_t effect = 0;
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_ITEMACTION].head; a != nullptr; a = a->next) {
        if (a->id == ACTOR_OCEFF_SPOT || a->id == ACTOR_OCEFF_STORM || a->id == ACTOR_OCEFF_WIPE ||
            a->id == ACTOR_OCEFF_WIPE2 || a->id == ACTOR_OCEFF_WIPE3 || a->id == ACTOR_OCEFF_WIPE4) {
            effect = a->id;
            break;
        }
    }
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "octrace frame=%u msg=%d ocmode=%d act=%d song=%d suns=%d pb=%d,%d,%d shown=%d buf=%d task=%d "
                  "eff=0x%X trans=%d time=0x%04X speed=%d",
                  gPlayState->state.frames, msg.msgMode, msg.ocarinaMode, msg.ocarinaAction, msg.lastPlayedSong,
                  gSaveContext.sunsSongState, pb->pos, pb->state, pb->buttonIndex, shown, bufPos,
                  gAudioContext.totalTaskCnt, static_cast<unsigned>(effect), gPlayState->transitionTrigger,
                  static_cast<unsigned>(gSaveContext.dayTime), gTimeSpeed);
    WriteMarker(buf);
}

// "agenttest ocstall": a game-thread hitch on demand, placed by the playback's own clock. The audio
// thread is paced by the output device, not by the game, so it keeps producing through the hold and
// the next AudioOcarina_Update sees the whole gap as one step - which is what a load hitch does to a
// playback in SoH, and what ended #162's playbacks early.
void MaybeOcStall() {
    if (gPlayState->msgCtx.msgMode != MSGMODE_DISPLAY_SONG_PLAYED) {
        sOcPlaybackTicks = -1;
        return;
    }
    sOcPlaybackTicks++;
    if (sOcStallMs <= 0 || sOcPlaybackTicks != sOcStallAt) {
        return;
    }
    const OcarinaStaff* pb = AudioOcarina_GetPlaybackStaff();
    char buf[96];
    std::snprintf(buf, sizeof(buf), "ocstall ms=%d at=%d pb=%d,%d task=%d", sOcStallMs, sOcStallAt, pb->pos,
                  pb->state, gAudioContext.totalTaskCnt);
    std::this_thread::sleep_for(std::chrono::milliseconds(sOcStallMs));
    sOcStallMs = 0;
    WriteMarker(buf);
}

// The event rings gameplay prototypes record into instead of doing file I/O of their own, which is
// what keeps the marker channel this file's. They must be drained in EVERY session, not only in agent
// mode: the zone director's ring holds seven unread events and discards everything after that, so
// while this ran in agent mode only, a human session - the one where somebody is actually listening
// - silently lost every event after the seventh (sturdy-bassoon#97). `sink` is WriteMarker in agent
// mode and LogEvent otherwise.
void DrainEvents(void (*sink)(const std::string&)) {
    // Wider than any producer's own slot, so a line is never truncated HERE rather than where it was
    // written - a silent truncation in the sink would be the same bug for every channel at once. The
    // zone director's `advance` line reached ~240 characters when #90 P3 gave it track names, an
    // imported track's resolved sequence number and a second fade field.
    char event[512];
    // Trigger events from the distance-based room prototype (sturdy-bassoon#6 Exp 4). At most one
    // event per tick, and this runs every tick, so nothing queues.
    if (RoomDist_TakeEvent(event, sizeof(event))) {
        sink(std::string("roomdist ") + event);
    }
    // Zone music director events (sturdy-bassoon#90 P0). This is not decoration: the agent loop
    // screenshots and reads FPS and cannot hear a thing, so without this channel every phase of the
    // music work needs a human at the keyboard to close. The director keeps a small ring rather than
    // one slot because a switch can emit a yield and a transition on the same tick.
    while (RsMusic_TakeEvent(event, sizeof(event))) {
        sink(std::string("rs_music ") + event);
    }
}

void OnGameFrameUpdateAgentTest() {
    GameState* logoState = sLogoState;
    sLogoState = nullptr;
    sTickCounter++;
    if (sTickStarted) {
        sTickStarted = false;
        const double tickMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sTickStart).count();
        sTickSumMs += tickMs;
        sTickMaxMs = std::max(sTickMaxMs, tickMs);
        sTickSamples++;
    }

    // Console logo, first tick only: the one getenv a non-agent session ever pays. It has to be the
    // first tick because a BootSequence of FileSelect or DebugWarpScreen ends the logo state right
    // there. This runs after every OnZTitleUpdate hook of the tick, so setting the
    // next game state here wins over whichever one they set.
    if (logoState != nullptr && gPlayState == nullptr) {
        static bool decided = false;
        if (!decided) {
            decided = true;
            sAgentMode = AgentModeRequested();
            // Fast3D's frame-detail timers feed the perf line's frame account; an ordinary session skips them.
            Fast::gPerfFrameDetail = sAgentMode;
            if (sAgentMode) {
                WriteMarker("session pid=" + std::to_string(AGENTTEST_GETPID()));
                BootToPlay(logoState);
            }
        }
        return;
    }

    // Outside agent mode the event rings are drained on every tick, whatever the game state, into
    // the engine log - and nothing else below runs. Agent mode keeps its old gate so its markers
    // still follow `ready`; events recorded during a load wait in the ring, as they always have.
    if (!sAgentMode) {
        DrainEvents(LogEvent);
        return;
    }
    if (!InNormalPlay() || !sReady) {
        return;
    }
    DrainEvents(WriteMarker);
    const int16_t room = gPlayState->roomCtx.curRoom.num;
    if (room != sLastRoom) {
        if (sLastRoom >= 0) {
            // pos= is where Link stood on the tick the room actually changed - the figure a
            // transition-trigger comparison needs, since latency is measured in units from the
            // boundary rather than in ticks (sturdy-bassoon#6 Exp 4).
            Player* player = GET_PLAYER(gPlayState);
            char buf[160];
            std::snprintf(buf, sizeof(buf), "room_changed from=%d to=%d frame=%u pos=%.1f,%.1f,%.1f", sLastRoom,
                          room, gPlayState->state.frames, player->actor.world.pos.x, player->actor.world.pos.y,
                          player->actor.world.pos.z);
            WriteMarker(buf);
        }
        sLastRoom = room;
    }
    if (sPerfInterval > 0 && sTickCounter % static_cast<uint32_t>(sPerfInterval) == 0) {
        EmitPerf();
    }
    if (sTickCounter % POLL_INTERVAL == 0 && sInputFramesLeft == 0) {
        ConsumeCommands();
    }
    // After command consumption, so the tick a goto lands in shows the freshly written position.
    if (sTraceTicksLeft > 0 && InNormalPlay()) {
        EmitTrace("post");
        sTraceTicksLeft--;
    }
    if (sOcTraceTicksLeft > 0 && InNormalPlay()) {
        EmitOcTrace();
        sOcTraceTicksLeft--;
    }
    if (sLateReadTraceLeft > 0 && InNormalPlay()) {
        EmitLateReadTrace();
        sLateReadTraceLeft--;
    }
    // After the octrace line, so the tick the hold lands in reads as it was before the hold.
    if (InNormalPlay()) {
        MaybeOcStall();
    }
}

// Fires after the pad data for this tick was read and before Player_Update consumes it. The injection
// used to live here, writing gameState->input[0]; it moved into the pad manager (InjectPad) because the
// ocarina never reads that copy (sturdy-bassoon#161). What is left is the tick clock and the trace.
void OnGameStateMainStartAgentTest() {
    if (!sAgentMode) {
        return;
    }
    // The trace write goes *before* the tick clock starts. It appends a line to two files, which is
    // tens of microseconds - small, but it was landing inside the timed window and inflating
    // tick_ms/tick_max_ms by ~0.1-0.15 ms on Release, where an ordinary tick is 0.4-0.5 ms. Found
    // while measuring room-transition hitches (sturdy-bassoon#6 Exp 4), where a trace-armed
    // crossing read high for a reason that had nothing to do with the crossing. The "post" trace
    // is already outside the window (OnGameFrameUpdate reads the clock before emitting anything).
    if (sTraceTicksLeft > 0) {
        EmitTrace("pre");
    }
    sTickStart = std::chrono::steady_clock::now();
    sTickStarted = true;
    // The suspend/resume line InjectPad queued this frame, finished with the edges game code actually
    // received from it: gameState->input[0] was filled from the pad manager a moment ago. A resumed
    // injection must show no fresh press of its own buttons, a suspended one no release.
    if (!sEdgeMarker.empty() && InNormalPlay()) {
        const Input& in = gPlayState->state.input[0];
        char edges[48];
        std::snprintf(edges, sizeof(edges), " game_press=0x%04X game_rel=0x%04X",
                      static_cast<unsigned>(in.press.button & 0xFFFF), static_cast<unsigned>(in.rel.button & 0xFFFF));
        WriteMarker(sEdgeMarker + edges);
    }
    sEdgeMarker.clear();
}

std::string DescribeButtons(CONTROLLERBUTTONS_T mask);

// Vanilla pause (kaleido) or its debug menu is up. Requires InNormalPlay().
bool VanillaPauseUp() {
    return gPlayState->pauseCtx.state != 0 || gPlayState->pauseCtx.debugState != 0;
}

void CancelInput(const char* reason) {
    if (sInputFramesLeft > 0) {
        sInputFramesLeft = 0;
        sInputPressPending = false;
        sInputSuspended = false;
        sDeferredButtons = 0;
        sInputSchedule.clear();
        sListenGate = -1;
        WriteMarker(std::string("input_done reason=") + reason);
    }
}

// Controller 1 in the pad manager's own Input (padmgr.c, PadMgr_ProcessInputs), after the real pad was
// copied in and before press/rel are derived from prev -> cur. Every reader downstream sees the result:
// game.c's per-tick copy that Player and kaleido read, and AudioOcarina_ReadControllerInput, which asks
// the pad manager directly. That second one is why this is here and not in OnGameStateMainStart, which
// wrote only the per-tick copy and so could never play a note (sturdy-bassoon#161).
//
// The gating decision reads the play state as the previous tick left it - which is what the old hook
// saw too, since nothing runs between the two.
void InjectPad(Input* input) {
    if (!sAgentMode || !InNormalPlay()) {
        return;
    }
    // A held button is a pad state, not a timed injection: it is down on every frame, paused or not.
    input->cur.button |= sHeldButtons;
    if (sInputFramesLeft <= 0) {
        return;
    }
    // Only frames Player_Update will actually read count: paused or mid-transition the stick is ignored.
    // `kaleidoinput on` lifts the pause half: kaleido reads the same input struct Player does. The ocarina
    // reads the pad under pause regardless, so `ocarina`/`song` count there on their own.
    if ((VanillaPauseUp() && !sKaleidoInput && !sInputCountsInPause) ||
        gPlayState->transitionTrigger != TRANS_TRIGGER_OFF) {
        // Suspended, not ended: the old per-tick injection simply kept holding across these frames, with
        // no release and no second press. Hide the real pad's gap from the edges the pad manager derives -
        // no `rel` now, and (below) no fresh press when the injection resumes. Not for a schedule, whose
        // buttons change frame to frame and whose notes each want their own edge.
        if (sInputSchedule.empty()) {
            input->prev.button &= ~sInputButtons;
            if (!sInputSuspended) {
                sEdgeMarker = std::string("input_suspended reason=") +
                            (gPlayState->transitionTrigger != TRANS_TRIGGER_OFF ? "transition" : "pause") +
                            " frames_left=" + std::to_string(sInputFramesLeft) +
                              " buttons=" + DescribeButtons(sInputButtons);
            }
            sInputSuspended = true;
        }
        return;
    }
    if (sInputSuspended) {
        if (!sInputPressPending) {
            input->prev.button |= sInputButtons;
        }
        sInputSuspended = false;
        sEdgeMarker = "input_resumed frames_left=" + std::to_string(sInputFramesLeft) +
                      " buttons=" + DescribeButtons(sInputButtons);
    }
    if (!sInputSchedule.empty()) {
        // `song`'s gate: the note schedule waits here, uncounted, until the ocarina is out and listening.
        if (static_cast<int32_t>(sScheduleNext) == sListenGate && !AudioOcarina_IsListening()) {
            if (--sListenWaitLeft <= 0) {
                CancelInput("ocarina_not_listening");
            }
            return;
        }
        sInputButtons = sInputSchedule[sScheduleNext++];
    }
    if (sDeferredButtons != 0 && sInputFramesLeft == sDeferredAtFramesLeft) {
        sInputButtons |= sDeferredButtons;
        sInputPressPending = true;
        sDeferredButtons = 0;
    }
    // `walkyaw`: the stick that runs Link toward sInputYaw through the camera as it stands this frame (Player's move
    // yaw is the camera's input yaw plus the stick's angle).
    if (sInputYawMag > 0) {
        const s16 rel = (s16)(sInputYaw - Camera_GetInputDirYaw(GET_ACTIVE_CAM(gPlayState)));
        sInputStickX = static_cast<int8_t>(lroundf(-sInputYawMag * Math_SinS(rel)));
        sInputStickY = static_cast<int8_t>(lroundf(sInputYawMag * Math_CosS(rel)));
    }
    // The stick replaces the real pad's; PadMgr_ProcessInputs applies the dead zone and clamp a real pad
    // gets (PadUtils_UpdateRelXY) right after this returns.
    input->cur.stick_x = sInputStickX;
    input->cur.stick_y = sInputStickY;
    input->cur.right_stick_x = sInputRightX;
    input->cur.right_stick_y = sInputRightY;
    input->cur.button |= sInputButtons;
    // The edge PadMgr_ProcessInputs derives misses one case: a press straight after a press of the same
    // button, with no released frame between them. Forcing it keeps `press A` meaning a fresh press.
    if (sInputPressPending) {
        input->press.button |= sInputButtons;
        sInputPressPending = false;
    }
    sInputFramesLeft--;
    if (sInputFramesLeft == 0) {
        sInputSchedule.clear();
        sListenGate = -1;
        WriteMarker("input_done");
    }
}

void StartInput(int32_t frames, int8_t stickX, int8_t stickY, CONTROLLERBUTTONS_T buttons,
                CONTROLLERBUTTONS_T deferredButtons = 0, int32_t deferredAtFrame = 0) {
    sInputStickX = stickX;
    sInputStickY = stickY;
    sInputYawMag = 0;
    sInputRightX = 0;
    sInputRightY = 0;
    sInputButtons = buttons;
    sInputPressPending = buttons != 0;
    // deferredAtFrame is 1-based from the start of the injection; convert to the frames-left
    // value InjectPad counts down through.
    sDeferredButtons = deferredButtons;
    sDeferredAtFramesLeft = frames - (deferredAtFrame - 1);
    sInputSchedule.clear();
    sScheduleNext = 0;
    sListenGate = -1;
    sInputCountsInPause = false;
    sInputSuspended = false;
    sInputFramesLeft = frames;
}

// `ocarina`/`song`: a per-frame schedule, edges derived by the pad manager rather than forced.
// listenGate is the schedule index that waits for the ocarina to listen, or -1.
void StartSchedule(std::vector<CONTROLLERBUTTONS_T> schedule, int32_t listenGate) {
    StartInput(static_cast<int32_t>(schedule.size()), 0, 0, 0);
    sInputSchedule = std::move(schedule);
    sListenGate = listenGate;
    sListenWaitLeft = kListenWaitFrames;
    sInputCountsInPause = true;
}

const std::vector<std::pair<const char*, CONTROLLERBUTTONS_T>>& ButtonNames() {
    static const std::vector<std::pair<const char*, CONTROLLERBUTTONS_T>> names = {
        { "A", BTN_A },         { "B", BTN_B },           { "Z", BTN_Z },     { "R", BTN_R },
        { "L", BTN_L },         { "START", BTN_START },   { "DUP", BTN_DUP }, { "DDOWN", BTN_DDOWN },
        { "DLEFT", BTN_DLEFT }, { "DRIGHT", BTN_DRIGHT }, { "CUP", BTN_CUP }, { "CDOWN", BTN_CDOWN },
        { "CLEFT", BTN_CLEFT }, { "CRIGHT", BTN_CRIGHT },
    };
    return names;
}

// "a,z,cup" -> {"A", "Z", "CUP"}. An empty text is one empty item, which no name matches.
std::vector<std::string> SplitUpperList(const std::string& text) {
    std::vector<std::string> items;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(',', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string name = text.substr(start, end - start);
        for (char& c : name) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        items.push_back(name);
        start = end + 1;
    }
    return items;
}

// "A,Z,CUP" -> button mask; returns false on an unknown name.
bool ParseButtons(const std::string& text, CONTROLLERBUTTONS_T* mask) {
    *mask = 0;
    for (const std::string& name : SplitUpperList(text)) {
        bool found = false;
        for (const auto& [candidate, bit] : ButtonNames()) {
            if (name == candidate) {
                *mask |= bit;
                found = true;
            }
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

// Button mask -> "A,Z", or "none".
std::string DescribeButtons(CONTROLLERBUTTONS_T mask) {
    std::string text;
    for (const auto& [name, bit] : ButtonNames()) {
        if (mask & bit) {
            text += (text.empty() ? "" : ",") + std::string(name);
        }
    }
    return text.empty() ? "none" : text;
}

// The ocarina's five notes, by the button that plays them on a stock pad or by pitch name, as
// OCARINA_BTN_* indices - the button actually pressed is AudioOcarina_GetNoteButton's, so a
// custom ocarina mapping is honoured.
bool ParseNotes(const std::string& text, std::vector<uint8_t>* notes) {
    static const std::vector<std::pair<const char*, uint8_t>> names = {
        { "A", OCARINA_BTN_A },          { "D4", OCARINA_BTN_A },          { "CDOWN", OCARINA_BTN_C_DOWN },
        { "F4", OCARINA_BTN_C_DOWN },    { "CRIGHT", OCARINA_BTN_C_RIGHT }, { "A4", OCARINA_BTN_C_RIGHT },
        { "CLEFT", OCARINA_BTN_C_LEFT }, { "B4", OCARINA_BTN_C_LEFT },     { "CUP", OCARINA_BTN_C_UP },
        { "D5", OCARINA_BTN_C_UP },
    };
    notes->clear();
    for (const std::string& name : SplitUpperList(text)) {
        const auto it = std::find_if(names.begin(), names.end(), [&](const auto& n) { return name == n.first; });
        if (it == names.end()) {
            return false;
        }
        notes->push_back(it->second);
    }
    return true;
}

// The twelve songs Link can play, in stock-pad buttons (the Scarecrow's is the player's own).
const std::vector<std::pair<const char*, const char*>>& SongNotes() {
    static const std::vector<std::pair<const char*, const char*>> songs = {
        { "zelda", "CLEFT,CUP,CRIGHT,CLEFT,CUP,CRIGHT" },
        { "epona", "CUP,CLEFT,CRIGHT,CUP,CLEFT,CRIGHT" },
        { "saria", "CDOWN,CRIGHT,CLEFT,CDOWN,CRIGHT,CLEFT" },
        { "sun", "CRIGHT,CDOWN,CUP,CRIGHT,CDOWN,CUP" },
        { "time", "CRIGHT,A,CDOWN,CRIGHT,A,CDOWN" },
        { "storms", "A,CDOWN,CUP,A,CDOWN,CUP" },
        { "minuet", "A,CUP,CLEFT,CRIGHT,CLEFT,CRIGHT" },
        { "bolero", "CDOWN,A,CDOWN,A,CRIGHT,CDOWN,CRIGHT,CDOWN" },
        { "serenade", "A,CDOWN,CRIGHT,CRIGHT,CLEFT" },
        { "requiem", "A,CDOWN,A,CRIGHT,CDOWN,A" },
        { "nocturne", "CLEFT,CRIGHT,CRIGHT,A,CLEFT,CRIGHT,CDOWN" },
        { "prelude", "CUP,CRIGHT,CUP,CRIGHT,CLEFT,CUP" },
    };
    return songs;
}

// Each note held `hold` frames, then released `gap` frames: the release is what gives the next note -
// even the same one - a fresh edge in the pad manager and in the ocarina's own previous-button copy.
// The ocarina drops the frame after every pitch change (sOcarinaDropInputTimer), so neither may be 1.
void AppendNotes(std::vector<CONTROLLERBUTTONS_T>* schedule, const std::vector<uint8_t>& notes, int32_t hold,
                 int32_t gap) {
    for (const uint8_t note : notes) {
        schedule->insert(schedule->end(), static_cast<size_t>(hold), AudioOcarina_GetNoteButton(note));
        schedule->insert(schedule->end(), static_cast<size_t>(gap), 0);
    }
}

// The C-button the ocarina is equipped on, or 0. The loop's debug save has it on C-right.
CONTROLLERBUTTONS_T OcarinaCButton() {
    static const CONTROLLERBUTTONS_T cButtons[] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT };
    for (int32_t i = 0; i < 3; i++) {
        const uint8_t item = gSaveContext.equips.buttonItems[i + 1];
        if (item == ITEM_OCARINA_FAIRY || item == ITEM_OCARINA_TIME) {
            return cButtons[i];
        }
    }
    return 0;
}

void OnOcarinaNoteAgentTest(uint8_t pitch, float modulator, int8_t bend) {
    if (!sAgentMode || pitch == sLastOcarinaPitch) {
        return;
    }
    sLastOcarinaPitch = pitch;
    if (pitch == OCARINA_PITCH_NONE) {
        return;
    }
    const char* note = pitch == OCARINA_PITCH_D4   ? "A"
                       : pitch == OCARINA_PITCH_F4 ? "CDOWN"
                       : pitch == OCARINA_PITCH_A4 ? "CRIGHT"
                       : pitch == OCARINA_PITCH_B4 ? "CLEFT"
                       : pitch == OCARINA_PITCH_D5 ? "CUP"
                                                   : "other";
    WriteMarker("ocarina_note pitch=" + std::to_string(pitch) + " note=" + note);
}

// Whole-string decimal integer; "40abc", "0x4000" and "" are rejected.
bool ParseInt(const std::string& text, int32_t* value) {
    try {
        size_t consumed = 0;
        const int parsed = std::stoi(text, &consumed);
        if (consumed != text.size()) {
            return false;
        }
        *value = parsed;
        return true;
    } catch (...) { return false; }
}

// Whole-string integer in 0..65535, decimal or 0x-prefixed hex - dayTime values are quoted in hex
// everywhere. The base is picked explicitly: base 0 would silently read a leading zero as octal.
bool ParseU16(const std::string& text, int32_t* value) {
    try {
        const bool hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
        size_t consumed = 0;
        const long parsed = std::stol(hex ? text.substr(2) : text, &consumed, hex ? 16 : 10);
        if (consumed != (hex ? text.size() - 2 : text.size()) || parsed < 0 || parsed > 0xFFFF) {
            return false;
        }
        *value = static_cast<int32_t>(parsed);
        return true;
    } catch (...) { return false; }
}

// Whole-string integer in 0..0xFFFFFFFF, decimal or 0x-prefixed hex. Same explicit-base reasoning
// as ParseU16; wider because a scene flag word is 32 bits and tests want to write a recognisable
// one like 0xDEADBEEF.
bool ParseU32(const std::string& text, uint32_t* value) {
    try {
        const bool hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
        size_t consumed = 0;
        const unsigned long long parsed = std::stoull(hex ? text.substr(2) : text, &consumed, hex ? 16 : 10);
        if (consumed != (hex ? text.size() - 2 : text.size()) || parsed > 0xFFFFFFFFull) {
            return false;
        }
        *value = static_cast<uint32_t>(parsed);
        return true;
    } catch (...) { return false; }
}

bool ParseFloat(const std::string& text, float* value) {
    try {
        size_t consumed = 0;
        const float parsed = std::stof(text, &consumed);
        if (consumed != text.size()) {
            return false;
        }
        *value = parsed;
        return true;
    } catch (...) { return false; }
}

// Optional argument: absent -> fallback, present but malformed -> false.
bool ParseIntArg(const std::vector<std::string>& args, size_t index, int32_t fallback, int32_t* value) {
    if (index >= args.size()) {
        *value = fallback;
        return true;
    }
    return ParseInt(args[index], value);
}

void OnZTitleUpdateAgentTest(void* gameState) {
    sLogoState = static_cast<GameState*>(gameState);
}

void OnSceneInitAgentTest(int16_t sceneNum) {
    sReady = false;
    sLastRoom = -1;
    if (sKeepInput && sInputFramesLeft > 0) {
        WriteMarker("input_kept reason=scene_change frames_left=" + std::to_string(sInputFramesLeft));
    } else {
        CancelInput("scene_change");
    }
    sKeepInput = false;
    sKaleidoInput = false;
    // Like kaleidoinput: a run that forgets `hold none` must not carry Z into the next test.
    if (sHeldButtons != 0) {
        sHeldButtons = 0;
        WriteMarker("hold buttons=none reason=scene_change");
    }
    if (sAgentMode) {
        WriteMarker("scene_loaded scene=" + Hex(sceneNum) + " entrance=" + Hex(gSaveContext.entranceIndex));
    }
}

// The owner's pad out of an agent game launched in the background (sturdy-bassoon#338; soh-agent.ps1's
// "Controller input" names the gap). With "Allow background inputs" off, the DX11 window blocks gamepads on
// WM_KILLFOCUS and unblocks them on WM_SETFOCUS, under libultraship's ALLOW_BACKGROUND_INPUTS_BLOCK_ID (gfx_dxgi.cpp).
// A window that never had focus never got the block, so the owner's controller drove it. Blocked here under the same
// id instead, so clicking the game unblocks it as before. The harness injects after the block (padmgr.c).
static void BlockPadsIfInBackground() {
#ifdef _WIN32
    // gfx_dxgi.cpp's ALLOW_BACKGROUND_INPUTS_BLOCK_ID, narrowed to the bridge's uint16_t exactly as gfx_dxgi.cpp's own
    // calls narrow it, so its WM_SETFOCUS lifts this block.
    const uint16_t kAllowBackgroundInputsBlockId = (uint16_t)95237930;
    if (CVarGetInteger(CVAR_ALLOW_BACKGROUND_INPUTS, 1) != 0) {
        return;
    }
    DWORD pid = 0;
    HWND fg = GetForegroundWindow();
    if (fg != nullptr) {
        GetWindowThreadProcessId(fg, &pid);
    }
    if (pid != GetCurrentProcessId()) {
        ControllerBlockGameInput(kAllowBackgroundInputsBlockId);
        WriteMarker("pads blocked reason=background_at_launch");
    }
#endif
}

void OnPlayerUpdateAgentTest() {
    if (sReady || !InNormalPlay()) {
        return;
    }
    sReady = true;
    if (sAgentMode) {
        BlockPadsIfInBackground();
        WriteMarker("ready scene=" + Hex(gPlayState->sceneNum) + " entrance=" + Hex(gSaveContext.entranceIndex));
    }
}

// Requires InNormalPlay().
std::string StateLine() {
    Player* player = GET_PLAYER(gPlayState);
    Camera* camera = GET_ACTIVE_CAM(gPlayState);
    Camera* mainCam = gPlayState->cameraPtrs[CAM_ID_MAIN];
    // Link's Z-targeting state: hostile lock-on, Z-targeting, friendly focus, parallel (sturdy-bassoon#272).
    const u32 zFlags = player->stateFlags1 & (PLAYER_STATE1_HOSTILE_LOCK_ON | PLAYER_STATE1_Z_TARGETING |
                                              PLAYER_STATE1_FRIENDLY_ACTOR_FOCUS | PLAYER_STATE1_PARALLEL);
    // The fixed fields run to about 270 characters, so this leaves ~280 for the scene name -
    // several times the longest the scene table can produce. snprintf truncates rather than
    // overflows either way; the headroom is so the name is not what gets truncated.
    char buf[512];
    // `name` last, and quoted, because it is the only field that can contain a space - so anything
    // splitting the line on whitespace still gets every other field intact.
    std::snprintf(buf, sizeof(buf),
                  "state scene=%s room=%d entrance=%s pos=%.1f,%.1f,%.1f yaw=%d age=%s time=%s night=%d "
                  "rupees=%d rupees_pending=%d frame=%u "
                  "cam_at=%.1f,%.1f,%.1f cam_eye=%.1f,%.1f,%.1f cam_setting=%d cam_mode=%d cam_dist=%.1f "
                  "lbox=%u/%u main_cam=%d/%d zflags=0x%X name=\"%s\"",
                  Hex(gPlayState->sceneNum).c_str(), gPlayState->roomCtx.curRoom.num,
                  Hex(gSaveContext.entranceIndex).c_str(), player->actor.world.pos.x, player->actor.world.pos.y,
                  player->actor.world.pos.z, player->actor.shape.rot.y,
                  gSaveContext.linkAge == LINK_AGE_CHILD ? "child" : "adult", Hex(gSaveContext.dayTime).c_str(),
                  gSaveContext.nightFlag, gSaveContext.rupees, gSaveContext.rupeeAccumulator, gPlayState->state.frames,
                  camera->at.x, camera->at.y, camera->at.z,
                  camera->eye.x, camera->eye.y, camera->eye.z, camera->setting, camera->mode, camera->dist,
                  ShrinkWindow_GetCurrentVal(), ShrinkWindow_GetVal(), mainCam->status, mainCam->mode,
                  static_cast<unsigned>(zFlags), SohUtils::GetSceneName(gPlayState->sceneNum).c_str());
    return buf;
}

// The shared tail of every subcommand that changes or reports where Link is: emit a state marker
// and mirror it into the command's output.
int32_t EmitState(std::string* output) {
    const std::string line = StateLine();
    WriteMarker(line);
    if (output) {
        *output += line;
    }
    return 0;
}

int32_t AgentTestCommand(std::shared_ptr<Ship::Console> console, const std::vector<std::string>& args,
                         std::string* output) {
    if (args.size() >= 3 && args[1] == "perf") {
        try {
            sPerfInterval = std::stoi(args[2]);
        } catch (...) {
            if (output) {
                *output += "perf interval must be an integer number of game ticks";
            }
            return 1;
        }
        if (output) {
            *output += "perf interval set to " + std::to_string(sPerfInterval) + " ticks";
        }
        return 0;
    }
    if (args.size() >= 2 &&
        (args[1] == "state" || args[1] == "goto" || args[1] == "walk" || args[1] == "walkyaw" || args[1] == "look" ||
         args[1] == "press" ||
         args[1] == "rooms" || args[1] == "camclear" || args[1] == "ray" ||
         args[1] == "time" || args[1] == "trace" || args[1] == "octrace" || args[1] == "ocstall" ||
         args[1] == "fog" || args[1] == "uncull" || args[1] == "env" ||
         args[1] == "kill" || args[1] == "benchspawn" || args[1] == "benchcheck" || args[1] == "benchnudge" ||
         args[1] == "ocarina" || args[1] == "song") &&
        !InNormalPlay()) {
        if (output) {
            *output += "no scene loaded";
        }
        return 1;
    }
    // ORs ACTOR_FLAG_UPDATE_CULLING_DISABLED onto every resident actor except the player
    // (sturdy-bassoon#50). Most props evaluate their AC/OC distance gates only when their update
    // runs, and their updates are camera-frustum-culled - so a measurement ring's subscription
    // count would otherwise depend on where the camera points. This removes exactly that
    // confound; the distance gates themselves still apply. One-shot over actors alive right now:
    // re-issue after every spawn batch. Nothing persists - a scene load spawns fresh actors
    // without the flag.
    if (args.size() >= 2 && args[1] == "uncull") {
        uint32_t n = 0;
        for (size_t i = 0; i < ARRAY_COUNT(gPlayState->actorCtx.actorLists); i++) {
            if (i == ACTORCAT_PLAYER) {
                continue;
            }
            for (Actor* actor = gPlayState->actorCtx.actorLists[i].head; actor != nullptr; actor = actor->next) {
                actor->flags |= ACTOR_FLAG_UPDATE_CULLING_DISABLED;
                n++;
            }
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "uncull n=%u", n);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Kills every live instance of one actor, never the player (sturdy-bassoon#90 P5). The zone
    // director's override tests have to END an encounter the loop cannot fight: walk/press cannot win
    // a sword fight, and a mini-boss hands sequence player 0 back from its Destroy function
    // (func_800F5B58). Actor_Kill is the vanilla removal path - the actor is deleted and its Destroy
    // runs on the next Actor_UpdateAll, as after a death minus the death animation - so whatever a
    // death would release is released. Takes an ActorDB name (En_Test) or a number, like SoH's own
    // `spawn`. rc=1 when nothing matched, so a run meant to end an encounter cannot end nothing and
    // read the quiet that follows as a pass.
    if (args.size() >= 3 && args[1] == "kill") {
        int32_t actorId = ActorDB::Instance->RetrieveId(args[2]);
        if (actorId < 0 && !ParseInt(args[2], &actorId)) {
            if (output) {
                *output += "kill needs an ActorDB name (e.g. En_Test) or a numeric actor id";
            }
            return 1;
        }
        uint32_t n = 0;
        for (size_t i = 0; i < ARRAY_COUNT(gPlayState->actorCtx.actorLists); i++) {
            if (i == ACTORCAT_PLAYER) {
                continue;
            }
            for (Actor* actor = gPlayState->actorCtx.actorLists[i].head; actor != nullptr; actor = actor->next) {
                if (actor->id == actorId) {
                    Actor_Kill(actor);
                    n++;
                }
            }
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "kill id=0x%X n=%u", static_cast<unsigned>(actorId) & 0xFFFF, n);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return n > 0 ? 0 : 1;
    }
    // Fast3D's frame-detail timers (Fast::gPerfFrameDetail): on from the start of an agent session, never in any
    // other. `off` stops them for the rest of the session or until `on`, so their own cost can be measured in place:
    // the frame account then reads 0, and the other fields are what a session without the timers would read.
    if (args.size() >= 2 && args[1] == "framedetail") {
        if (args.size() >= 3 && (args[2] == "on" || args[2] == "off")) {
            Fast::gPerfFrameDetail = args[2] == "on";
        } else if (args.size() >= 3) {
            if (output) {
                *output += "framedetail [on|off]";
            }
            return 1;
        }
        const std::string line = std::string("framedetail ") + (Fast::gPerfFrameDetail ? "on" : "off");
        WriteMarker(line);
        if (output) {
            *output += line;
        }
        return 0;
    }
    // The late depth readback (Fast::gLateDepthReadback, on by default in every launch): on DX11 the sun's lens flare
    // and the glow lights take their depth from the read issued a tick earlier instead of waiting for the GPU.
    // `off` goes back to the synchronous read for the rest of the session, never saved, so the two can be compared.
    // `trace <ticks>` emits one EmitLateReadTrace line a tick (0 stops it).
    if (args.size() >= 2 && args[1] == "lateread") {
        int32_t ticks = 0;
        if (args.size() >= 3 && (args[2] == "on" || args[2] == "off")) {
            Fast::gLateDepthReadback = args[2] == "on";
        } else if (args.size() == 4 && args[2] == "trace" && ParseInt(args[3], &ticks) && ticks >= 0) {
            sLateReadTraceLeft = ticks;
        } else if (args.size() >= 3 && args[2] != "status") {
            if (output) {
                *output += "lateread [on|off|status|trace <ticks>]";
            }
            return 1;
        }
        const std::string line = std::string("lateread ") + (Fast::gLateDepthReadback ? "on" : "off");
        WriteMarker(line);
        if (output) {
            *output += line;
        }
        return 0;
    }
    // Six per-tick jobs that every launch skips while nothing has changed: Player_Draw's by-name lookups, the cosmetics
    // sweep, the queued-hook cleanup, every other display list drawn by name (gSPDisplayList), an RS NPC's archive
    // lookups (RsNpcModel.h, THE HELD ANSWERS) and a quest-giver's search for its model (RsNpc.c). `off` makes them run
    // every tick for the rest of the session, never saved, so the two can be compared. `status` counts since launch;
    // hook_left= is how many removals still sit in the queues now, which is 0 for anything queued before this tick's
    // cleanup.
    if (args.size() >= 2 && args[1] == "tickup") {
        bool memo = gLinkLookupMemo;
        bool cosm = gCosmeticsSkipIdleSweep;
        bool hooks = GameInteractor::skipIdleHookCleanup;
        bool dlist = gDrawLookupMemo;
        bool npc = gRsNpcHoldTables != 0;
        bool model = gRsNpcHoldModel != 0;
        bool verify = gLinkLookupVerify;
        bool ok = true;
        if (args.size() == 3 && (args[2] == "on" || args[2] == "off")) {
            memo = cosm = hooks = dlist = npc = model = args[2] == "on";
        } else if (!(args.size() == 3 && args[2] == "status")) {
            ok = args.size() % 2 == 0;
            for (size_t i = 2; ok && i < args.size(); i += 2) {
                bool* target = args[i] == "memo"     ? &memo
                               : args[i] == "cosm"   ? &cosm
                               : args[i] == "hooks"  ? &hooks
                               : args[i] == "dlist"  ? &dlist
                               : args[i] == "npc"    ? &npc
                               : args[i] == "model"  ? &model
                               : args[i] == "verify" ? &verify
                                                     : nullptr;
                ok = target != nullptr && (args[i + 1] == "0" || args[i + 1] == "1");
                if (ok) {
                    *target = args[i + 1] == "1";
                }
            }
        }
        if (!ok) {
            if (output) {
                *output += "tickup [on|off|status]|[memo|cosm|hooks|dlist|npc|model|verify <0|1>]...";
            }
            return 1;
        }
        gLinkLookupMemo = memo;
        gCosmeticsSkipIdleSweep = cosm;
        GameInteractor::skipIdleHookCleanup = hooks;
        gDrawLookupMemo = dlist;
        gRsNpcHoldTables = npc ? 1 : 0;
        gRsNpcHoldModel = model ? 1 : 0;
        gLinkLookupVerify = verify;
        size_t hookLeft = 0;
        // The hook table is a list of DEFINE_HOOK lines; including it with our own DEFINE_HOOK pastes one line of code
        // per hook type (an "X macro").
#define DEFINE_HOOK(name, _)                                                                  \
    hookLeft += GameInteractor::HooksToUnregister<GameInteractor::name>::hooks.size() +       \
                GameInteractor::HooksToUnregister<GameInteractor::name>::hooksForID.size() +  \
                GameInteractor::HooksToUnregister<GameInteractor::name>::hooksForPtr.size() + \
                GameInteractor::HooksToUnregister<GameInteractor::name>::hooksForFilter.size()
#include "soh/Enhancements/game-interactor/GameInteractor_HookTable.h"
#undef DEFINE_HOOK
        char buf[640];
        std::snprintf(buf, sizeof(buf),
                      "tickup memo=%d cosm=%d hooks=%d verify=%d hits=%llu fills=%llu clears=%llu stale=%llu entries=%u "
                      "buckets=%u sweeps=%llu hook_passes=%llu hook_left=%zu dlist=%d npc=%d model=%d npc_hits=%llu "
                      "npc_fills=%llu npc_stale=%llu model_hits=%llu model_stale=%llu",
                      memo, cosm, hooks, verify, (unsigned long long)gLinkLookupStats.hits,
                      (unsigned long long)gLinkLookupStats.fills, (unsigned long long)gLinkLookupStats.clears,
                      (unsigned long long)gLinkLookupStats.stale, gLinkLookupStats.entries, gLinkLookupStats.buckets,
                      (unsigned long long)gCosmeticsSweeps, (unsigned long long)GameInteractor::hookCleanupPasses,
                      hookLeft, dlist, npc, model, (unsigned long long)gRsNpcHeldStats.tableHits,
                      (unsigned long long)gRsNpcHeldStats.tableFills, (unsigned long long)gRsNpcHeldStats.tableStale,
                      (unsigned long long)gRsNpcHeldStats.modelHits, (unsigned long long)gRsNpcHeldStats.modelStale);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // The settled floor check (RsSettle.h): an Rs_Npc or Rs_ItemPickup standing still skips its move and floor check,
    // in every launch. off/on/verify last for the session and zero the counts; `refresh` is the ticks between a settled
    // actor's full checks, 20 when not given.
    if (args.size() >= 2 && args[1] == "settle") {
        const std::string sub = args.size() > 2 ? args[2] : "status";
        const int32_t mode = sub == "off"      ? RS_SETTLE_OFF
                             : sub == "on"     ? RS_SETTLE_ON
                             : sub == "verify" ? RS_SETTLE_VERIFY
                                               : -1;
        const bool takesRefresh = mode == RS_SETTLE_ON || mode == RS_SETTLE_VERIFY;
        int32_t refresh = 0;
        if ((mode < 0 && sub != "status") || args.size() > (takesRefresh ? 4u : 3u) ||
            !ParseIntArg(args, 3, 20, &refresh) || refresh < 1) {
            if (output) {
                *output += "settle [status]|off|on [refresh]|verify [refresh]";
            }
            return 1;
        }
        if (mode >= 0) {
            gRsSettleMode = mode;
            RsSettle_ResetStats();
        }
        if (takesRefresh) {
            gRsSettleRefresh = refresh;
        }
        RsSettleStats stats = {};
        if (gPlayState != nullptr) {
            RsSettle_GetStats(gPlayState, &stats);
        }
        char buf[240];
        std::snprintf(buf, sizeof(buf),
                      "settle mode=%s refresh=%d skips=%u full=%u wake_moved=%u wake_pushed=%u wake_dyna=%u "
                      "wake_resumed=%u wake_refresh=%u mismatches=%u",
                      gRsSettleMode == RS_SETTLE_OFF  ? "off"
                      : gRsSettleMode == RS_SETTLE_ON ? "on"
                                                      : "verify",
                      gRsSettleRefresh, stats.skips, stats.full, stats.wakes[RS_SETTLE_WAKE_MOVED],
                      stats.wakes[RS_SETTLE_WAKE_PUSHED], stats.wakes[RS_SETTLE_WAKE_DYNA],
                      stats.wakes[RS_SETTLE_WAKE_RESUMED], stats.wakes[RS_SETTLE_WAKE_REFRESH], stats.mismatches);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // The far-actor stand-down (RsStandDown.h): an Rs_Npc or Rs_ItemPickup far from Link keeps its collider off the OC
    // list and, farther still, skips its update, in every launch. off/on last for the session and zero the counts; `on`
    // without distances goes back to the defaults. Distances under Link's talk range (110) stop him talking to anyone:
    // for tests only.
    if (args.size() >= 2 && args[1] == "standdown") {
        // static: read once, the first time, before anything here has changed them.
        static const float sDefaults[] = { gRsStandDownColliderDist, gRsStandDownUpdateDist, gRsStandDownBand };
        const std::string sub = args.size() > 2 ? args[2] : "status";
        float collider = sDefaults[0];
        float update = sDefaults[1];
        float band = sDefaults[2];
        const bool given = sub == "on" && args.size() == 6;
        const bool parsed =
            !given || (ParseFloat(args[3], &collider) && ParseFloat(args[4], &update) && ParseFloat(args[5], &band));
        if ((sub != "status" && sub != "off" && sub != "on") || (args.size() > 3 && !given) || !parsed ||
            !(band >= 0.0f && band <= collider && collider <= update)) {
            if (output) {
                *output += "standdown [status]|off|on [<collider> <update> <band>], band <= collider <= update";
            }
            return 1;
        }
        if (sub != "status") {
            gRsStandDown = sub == "on" ? 1 : 0;
            RsStandDown_ResetStats();
        }
        if (sub == "on") {
            gRsStandDownColliderDist = collider;
            gRsStandDownUpdateDist = update;
            gRsStandDownBand = band;
        }
        RsStandDownStats stats = {};
        if (gPlayState != nullptr) {
            RsStandDown_GetStats(gPlayState, &stats);
        }
        char buf[300];
        std::snprintf(buf, sizeof(buf),
                      "standdown mode=%s collider=%.0f update=%.0f band=%.0f updates=%u stood=%u offlist=%u closes=%u "
                      "opens=%u downs=%u wake_near=%u wake_moved=%u kept_busy=%u",
                      gRsStandDown ? "on" : "off", gRsStandDownColliderDist, gRsStandDownUpdateDist, gRsStandDownBand,
                      stats.updates, stats.stood, stats.offList, stats.closes, stats.opens, stats.downs, stats.wakeNear,
                      stats.wakeMoved, stats.keptBusy);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // How a tick's matrix operations are recorded for the in-between frames (frame_interpolation.h).
    if (args.size() >= 2 && args[1] == "firec") {
        const std::string sub = args.size() > 2 ? args[2] : "status";
        static const char* const kModes[] = { "off", "on", "verify" }; // by FrameInterpolationRecordMode
        const auto mode = std::find(std::begin(kModes), std::end(kModes), sub);
        if ((sub != "status" && mode == std::end(kModes)) || args.size() > 3) {
            if (output) {
                *output += "firec [status]|off|on|verify";
            }
            return 1;
        }
        if (sub != "status") {
            FrameInterpolation_SetRecordMode((FrameInterpolationRecordMode)(mode - std::begin(kModes)));
        }
        FrameInterpolationRecordStats stats;
        FrameInterpolation_GetRecordStats(&stats);
        char buf[300];
        std::snprintf(buf, sizeof(buf),
                      "firec mode=%s ops=%u children=%u kb=%zu new=%llu gone=%llu unpaired=%llu verify_frames=%llu "
                      "verify_mtx=%llu verify_pal=%llu bad=%llu",
                      kModes[stats.mode], stats.ops, stats.children, stats.bytes / 1024,
                      (unsigned long long)stats.childrenNew, (unsigned long long)stats.childrenGone,
                      (unsigned long long)stats.opsUnpaired, (unsigned long long)stats.verifyFrames,
                      (unsigned long long)stats.verifyMatrices, (unsigned long long)stats.verifyPalettes,
                      (unsigned long long)stats.verifyBad);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Every live copy of one actor: how many, how many on the ground, how many of those on a dynapoly floor, their
    // height range, and a hash of every position's bits in list order, newest first. Equal hashes from two runs of one
    // grid mean every copy stands in exactly the same place.
    //   benchcheck <actor>
    if (args.size() >= 2 && args[1] == "benchcheck") {
        const int32_t actorId = args.size() == 3 ? ActorDB::Instance->RetrieveId(args[2]) : -1;
        if (actorId < 0) {
            if (output) {
                *output += "benchcheck <ActorDB name>";
            }
            return 1;
        }
        uint32_t n = 0;
        uint32_t grounded = 0;
        uint32_t onDyna = 0;
        float yMin = 0.0f;
        float yMax = 0.0f;
        uint64_t hash = 14695981039346656037ULL; // FNV-1a's start value and, below, its multiplier
        for (const Actor* actor : LiveCopies(actorId)) {
            const Vec3f& pos = actor->world.pos;
            if (actor->bgCheckFlags & BGCHECKFLAG_GROUND) {
                grounded++;
                onDyna += actor->floorBgId != BGCHECK_SCENE ? 1 : 0;
            }
            yMin = n == 0 ? pos.y : std::min(yMin, pos.y);
            yMax = n == 0 ? pos.y : std::max(yMax, pos.y);
            n++;
            uint32_t bits[3];
            static_assert(sizeof(bits) == sizeof(pos), "a Vec3f is three floats");
            std::memcpy(bits, &pos, sizeof(bits));
            for (const uint32_t b : bits) {
                hash = (hash ^ b) * 1099511628211ULL;
            }
        }
        char buf[240];
        std::snprintf(buf, sizeof(buf),
                      "benchcheck actor=%s n=%u grounded=%u on_dyna=%u ymin=%.4f ymax=%.4f poshash=%016llx",
                      args[2].c_str(), n, grounded, onDyna, yMin, yMax, static_cast<unsigned long long>(hash));
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Moves every live copy of one actor by dx dy dz and adds vy to its upward speed: a teleport, or a throw.
    //   benchnudge <actor> <dx> <dy> <dz> [vy]
    if (args.size() >= 2 && args[1] == "benchnudge") {
        const int32_t actorId = args.size() == 6 || args.size() == 7 ? ActorDB::Instance->RetrieveId(args[2]) : -1;
        Vec3f d;
        float vy = 0.0f;
        if (actorId < 0 || !ParseFloat(args[3], &d.x) || !ParseFloat(args[4], &d.y) || !ParseFloat(args[5], &d.z) ||
            (args.size() == 7 && !ParseFloat(args[6], &vy))) {
            if (output) {
                *output += "benchnudge <ActorDB name> <dx> <dy> <dz> [vy]";
            }
            return 1;
        }
        const std::vector<Actor*> copies = LiveCopies(actorId);
        for (Actor* actor : copies) {
            actor->world.pos.x += d.x;
            actor->world.pos.y += d.y;
            actor->world.pos.z += d.z;
            actor->velocity.y += vy;
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "benchnudge n=%zu", copies.size());
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return copies.empty() ? 1 : 0;
    }
    // A grid of world-resident actors BEHIND Link, for measuring what an actor costs a tick:
    //   benchspawn <actor> <n> [params] [dist] [cols] [spacing] [rotx]
    // <actor> is an ActorDB name (Rs_Npc, Rs_ItemPickup). Row 0 is `dist` behind Link, `cols` wide at `spacing`;
    // each further row is `spacing` further back. Each actor spawns 60 units up, so gravity settles it onto the
    // floor below. `params` and `rotx` go to Actor_Spawn as they are: Rs_Npc reads params as its NpcId (0, the
    // Cook, spawns his Rs_NpcModel child as a scene placement does); Rs_ItemPickup reads params as the item and
    // rotx as the count. The marker reports how many spawned (the actor heap can refuse), the heap left, and the
    // static-collision cell under the grid's middle beside the scene's worst: dense or open ground. rc=1 unless
    // all n spawned.
    if (args.size() >= 4 && args[1] == "benchspawn") {
        const int32_t actorId = ActorDB::Instance->RetrieveId(args[2]);
        int32_t n = 0;
        int32_t params = 0;
        int32_t cols = 10;
        int32_t rotx = 0;
        float dist = 600.0f;
        float spacing = 60.0f;
        if (actorId < 0 || !ParseInt(args[3], &n) || n < 0 || n > 2000 || !ParseIntArg(args, 4, 0, &params) ||
            (args.size() > 5 && !ParseFloat(args[5], &dist)) || !ParseIntArg(args, 6, 10, &cols) || cols < 1 ||
            (args.size() > 7 && !ParseFloat(args[7], &spacing)) || !ParseIntArg(args, 8, 0, &rotx)) {
            if (output) {
                *output += "benchspawn <ActorDB name> <n 0-2000> [params] [dist] [cols] [spacing] [rotx]";
            }
            return 1;
        }
        Player* player = GET_PLAYER(gPlayState);
        const s16 yaw = player->actor.shape.rot.y;
        const float fx = Math_SinS(yaw);
        const float fz = Math_CosS(yaw);
        const Vec3f base = player->actor.world.pos;
        int32_t spawned = 0;
        for (int32_t i = 0; i < n; i++) {
            const float back = dist + (i / cols) * spacing;
            const float lateral = ((i % cols) - (cols - 1) * 0.5f) * spacing;
            const float x = base.x - fx * back + fz * lateral;
            const float z = base.z - fz * back - fx * lateral;
            if (Actor_Spawn(&gPlayState->actorCtx, gPlayState, static_cast<s16>(actorId), x, base.y + 60.0f, z,
                            static_cast<s16>(rotx), yaw, 0, static_cast<s16>(params)) != nullptr) {
                spawned++;
            }
        }
        u32 heapMaxFree;
        u32 heapFree;
        u32 heapAlloc;
        ZeldaArena_GetSizes(&heapMaxFree, &heapFree, &heapAlloc);
        if (sCellStatsScene != gPlayState->sceneNum) {
            RefreshCellStats();
            sCellStatsScene = gPlayState->sceneNum;
        }
        // The static-collision cell under the grid's middle and its poly-list length (a point outside the scene's
        // collision bounds reads the nearest cell on its edge).
        const float midBack = dist + ((n > 0 ? (n - 1) / cols : 0) * spacing) * 0.5f;
        Vec3f mid = { base.x - fx * midBack, base.y + 30.0f, base.z - fz * midBack };
        Vec3i sector;
        BgCheck_GetStaticLookupIndicesFromPos(&gPlayState->colCtx, &mid, &sector);
        const CollisionContext& cc = gPlayState->colCtx;
        const StaticLookup* midCell =
            cc.lookupTbl + sector.x + sector.y * cc.subdivAmount.x + sector.z * cc.subdivAmount.x * cc.subdivAmount.y;
        const uint32_t midLen = CellListLength(cc, midCell->floor.head) + CellListLength(cc, midCell->wall.head) +
                                CellListLength(cc, midCell->ceiling.head);
        char buf[400];
        std::snprintf(buf, sizeof(buf),
                      "benchspawn actor=%s id=0x%X n=%d spawned=%d params=%d dist=%.0f cols=%d spacing=%.0f yaw=%d "
                      "heap_free_kb=%u grid_mid=%.0f,%.0f,%.0f grid_mid_cell=%u cell_max=%u "
                      "cell_max_at=%.0f,%.0f,%.0f cell_size=%.0f,%.0f,%.0f",
                      args[2].c_str(), static_cast<unsigned>(actorId) & 0xFFFF, n, spawned, params, dist, cols,
                      spacing, static_cast<int>(yaw), heapFree / 1024, mid.x, mid.y, mid.z, midLen, sCellMax,
                      sCellMaxAt.x, sCellMaxAt.y, sCellMaxAt.z, sCellMaxSize.x, sCellMaxSize.y, sCellMaxSize.z);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return spawned == n ? 0 : 1;
    }
    if (args.size() >= 2 && args[1] == "state") {
        return EmitState(output);
    }
    if (args.size() >= 5 && args[1] == "goto") {
        Player* player = GET_PLAYER(gPlayState);
        Vec3f pos;
        int32_t yaw = player->actor.shape.rot.y;
        if (!ParseFloat(args[2], &pos.x) || !ParseFloat(args[3], &pos.y) || !ParseFloat(args[4], &pos.z) ||
            !ParseIntArg(args, 5, yaw, &yaw) || yaw < -32768 || yaw > 32767) {
            if (output) {
                *output += "goto needs numeric x y z and an optional yaw in -32768..32767";
            }
            return 1;
        }
        player->actor.world.pos = pos;
        // Writing world.pos alone is not a teleport: the engine sweeps the wall check along
        // prevPos -> world.pos as if Link moved there in one frame (BgCheck_CheckWallImpl), clamping
        // him to the first poly that line crosses. The hookshot landing syncs prevPos for the same
        // reason (Player_Action_80850AEC); the player needs home.pos moved too, because
        // Player_UpdateCommon rewrites prevPos from home.pos at the top of every update, and
        // fallStartHeight so a large Y jump does not read as an ongoing fall.
        player->actor.prevPos = pos;
        player->actor.home.pos = pos;
        player->fallStartHeight = static_cast<int16_t>(pos.y);
        if (args.size() >= 6) {
            player->actor.world.rot.y = static_cast<int16_t>(yaw);
            player->actor.shape.rot.y = static_cast<int16_t>(yaw);
            player->yaw = static_cast<int16_t>(yaw);
        }
        player->linearVelocity = 0.0f;
        // Tell the zone music director this was a teleport rather than a walk (sturdy-bassoon#90
        // s7). It switches immediately instead of waiting out the dwell timer, which is the whole
        // point of the signal being explicit: inferring it from a large position delta would
        // misfire on fast travel and on cutscene camera moves.
        RsMusic_NotifyWarped("teleport");
        return EmitState(output);
    }
    // walkyaw <frames> <world yaw> [magnitude]: walk toward a world heading, the stick re-aimed through the camera
    // every frame (sturdy-bassoon#262).
    if (args.size() >= 4 && args[1] == "walkyaw") {
        int32_t frames = 0;
        int32_t yaw = 0;
        int32_t mag = 80;
        if (!ParseInt(args[2], &frames) || frames <= 0 || frames > MAX_INPUT_FRAMES || !ParseInt(args[3], &yaw) ||
            !ParseIntArg(args, 4, 80, &mag) || mag < 1 || mag > kInjectStickMax) {
            if (output) {
                *output += "walkyaw needs frames in 1.." + std::to_string(MAX_INPUT_FRAMES) +
                           ", a world yaw and a magnitude in 1.." + std::to_string(kInjectStickMax);
            }
            return 1;
        }
        StartInput(frames, 0, 0, 0);
        sInputYaw = static_cast<int16_t>(yaw);
        sInputYawMag = mag;
        if (output) {
            *output += "walking " + std::to_string(frames) + " frames toward yaw " + std::to_string((int16_t)yaw) +
                       ", magnitude " + std::to_string(mag) + "; wait for input_done";
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "walk") {
        int32_t frames = 0;
        int32_t sx = 0;
        int32_t sy = 0;
        if (!ParseInt(args[2], &frames) || frames <= 0 || frames > MAX_INPUT_FRAMES || !ParseIntArg(args, 3, 0, &sx) ||
            !ParseIntArg(args, 4, 80, &sy)) {
            if (output) {
                *output += "walk needs frames in 1.." + std::to_string(MAX_INPUT_FRAMES) + " and integer stick values";
            }
            return 1;
        }
        sx = std::clamp(sx, -kInjectStickMax, kInjectStickMax);
        sy = std::clamp(sy, -kInjectStickMax, kInjectStickMax);
        // Optional mid-walk press: [buttons] [at_frame]. The buttons land with a fresh press edge on
        // the at_frame-th injected frame (1-based, default 1) and stay held to the end of the walk -
        // "walk 80 0 80 A 40" is a roll at full run speed, which sequential walk-then-press cannot do.
        CONTROLLERBUTTONS_T deferredMask = 0;
        int32_t deferredAt = 1;
        if (args.size() >= 6) {
            if (!ParseButtons(args[5], &deferredMask)) {
                if (output) {
                    *output += "unknown button; use A,B,Z,R,L,START,DUP,DDOWN,DLEFT,DRIGHT,CUP,CDOWN,CLEFT,CRIGHT";
                }
                return 1;
            }
            if (!ParseIntArg(args, 6, 1, &deferredAt) || deferredAt < 1 || deferredAt > frames) {
                if (output) {
                    *output += "walk press frame must be 1..frames";
                }
                return 1;
            }
        }
        StartInput(frames, static_cast<int8_t>(sx), static_cast<int8_t>(sy), 0, deferredMask, deferredAt);
        if (output) {
            *output += "walking " + std::to_string(frames) + " frames, stick " + std::to_string(sx) + "," +
                       std::to_string(sy);
            if (deferredMask != 0) {
                *output += ", pressing " + args[5] + " at frame " + std::to_string(deferredAt);
            }
            *output += "; wait for input_done";
        }
        return 0;
    }
    // The right stick held at (rx, ry) for N frames, left stick centred - what SoH's free look turns the
    // camera with (sturdy-bassoon#138). Same injection, frame budget and input_done as `walk`.
    if (args.size() >= 3 && args[1] == "look") {
        int32_t frames = 0;
        int32_t rx = 0;
        int32_t ry = 0;
        if (!ParseInt(args[2], &frames) || frames <= 0 || frames > MAX_INPUT_FRAMES || !ParseIntArg(args, 3, 80, &rx) ||
            !ParseIntArg(args, 4, 0, &ry)) {
            if (output) {
                *output += "look needs frames in 1.." + std::to_string(MAX_INPUT_FRAMES) + " and integer stick values";
            }
            return 1;
        }
        StartInput(frames, 0, 0, 0);
        sInputRightX = static_cast<int8_t>(std::clamp(rx, -kInjectStickMax, kInjectStickMax));
        sInputRightY = static_cast<int8_t>(std::clamp(ry, -kInjectStickMax, kInjectStickMax));
        if (output) {
            *output += "looking " + std::to_string(frames) + " frames, right stick " + std::to_string(sInputRightX) +
                       "," + std::to_string(sInputRightY) + "; wait for input_done";
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "press") {
        CONTROLLERBUTTONS_T mask = 0;
        if (!ParseButtons(args[2], &mask)) {
            if (output) {
                *output += "unknown button; use A,B,Z,R,L,START,DUP,DDOWN,DLEFT,DRIGHT,CUP,CDOWN,CLEFT,CRIGHT";
            }
            return 1;
        }
        int32_t frames = 2;
        if (!ParseIntArg(args, 3, 2, &frames) || frames < 1 || frames > MAX_INPUT_FRAMES) {
            if (output) {
                *output += "press frames must be 1.." + std::to_string(MAX_INPUT_FRAMES);
            }
            return 1;
        }
        StartInput(frames, 0, 0, mask);
        if (output) {
            *output += "holding " + args[2] + " for " + std::to_string(frames) + " frames; wait for input_done";
        }
        return 0;
    }
    // Buttons held under and between every other injection (sturdy-bassoon#161): the one way to keep one
    // button down while another is tapped and let go. Takes effect from the next frame and does not
    // block the command channel, so the line after it runs straight away.
    if (args.size() >= 2 && args[1] == "hold") {
        if (args.size() >= 3) {
            CONTROLLERBUTTONS_T mask = 0;
            std::string upper = args[2];
            for (char& c : upper) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            if (upper != "NONE" && !ParseButtons(args[2], &mask)) {
                if (output) {
                    *output += "hold needs none or buttons: A,B,Z,R,L,START,DUP,DDOWN,DLEFT,DRIGHT,CUP,CDOWN,CLEFT,CRIGHT";
                }
                return 1;
            }
            sHeldButtons = mask;
        }
        const std::string line = "hold buttons=" + DescribeButtons(sHeldButtons);
        WriteMarker(line);
        if (output) {
            *output += line;
        }
        return 0;
    }
    // SoH's own gameplay counters, as the Stats window keeps them - the count of an ACTION, where a
    // position only shows its result. rolls= is what proves a held button was not pressed twice
    // (sturdy-bassoon#161's suspend check): Player_SetupRoll counts every roll it starts.
    if (args.size() >= 2 && args[1] == "stats") {
        const std::string line = "stats rolls=" + std::to_string(gSaveContext.ship.stats.count[COUNT_ROLLS]) +
                                 " sword_swings=" + std::to_string(gSaveContext.ship.stats.count[COUNT_SWORD_SWINGS]);
        WriteMarker(line);
        if (output) {
            *output += line;
        }
        return 0;
    }
    // Notes on the ocarina, or a named song (sturdy-bassoon#161). Both wait - uncounted, up to
    // kListenWaitFrames - for the ocarina to listen before the first note, so a note never lands on a
    // closing textbox or a demo still playing; `song` first takes the ocarina out if nothing is paused
    // and it is not already listening.
    if (args.size() >= 3 && (args[1] == "ocarina" || args[1] == "song")) {
        std::vector<uint8_t> notes;
        int32_t hold = 6;
        int32_t gap = 4;
        if (args[1] == "song") {
            std::string name = args[2];
            for (char& c : name) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            const auto& songs = SongNotes();
            const auto it = std::find_if(songs.begin(), songs.end(), [&](const auto& s) { return name == s.first; });
            if (it == songs.end()) {
                if (output) {
                    *output += "unknown song; use zelda epona saria sun time storms minuet bolero serenade requiem "
                               "nocturne prelude";
                }
                return 1;
            }
            ParseNotes(it->second, &notes);
        } else if (!ParseNotes(args[2], &notes) || !ParseIntArg(args, 3, 6, &hold) || !ParseIntArg(args, 4, 4, &gap) ||
                   hold < 2 || hold > 40 || gap < 2 || gap > 40) {
            if (output) {
                *output += "ocarina needs notes A,CDOWN,CRIGHT,CLEFT,CUP (or D4,F4,A4,B4,D5) and hold/gap in 2..40";
            }
            return 1;
        }
        std::vector<CONTROLLERBUTTONS_T> schedule;
        // Either pause menu up - vanilla's or the scroll (which freezes the world without touching
        // pauseCtx) - means a play-along: pressing the ocarina's C-button there would not take it out.
        const bool paused = VanillaPauseUp() || RsMenu_IsOpen();
        std::string takeOut = "no";
        if (args[1] == "song" && !paused && !AudioOcarina_IsListening()) {
            const CONTROLLERBUTTONS_T cButton = OcarinaCButton();
            if (cButton == 0) {
                if (output) {
                    *output += "song: no ocarina on a C-button to take out";
                }
                return 1;
            }
            // Pressed, then released before the wait: the ocarina ignores notes while the button that
            // started it is still down (sOcarinaInputButtonStart).
            schedule.insert(schedule.end(), 2, cButton);
            schedule.insert(schedule.end(), 2, 0);
            takeOut = DescribeButtons(cButton);
        }
        const int32_t gate = static_cast<int32_t>(schedule.size());
        AppendNotes(&schedule, notes, hold, gap);
        const size_t frames = schedule.size();
        StartSchedule(std::move(schedule), gate);
        if (output) {
            *output += args[1] + " " + args[2] + ": " + std::to_string(notes.size()) + " notes, " +
                       std::to_string(frames) + " frames, take_out=" + takeOut + "; wait for input_done";
        }
        return 0;
    }
    if (args.size() >= 2 && args[1] == "camclear") {
        // Whether the active camera's near clip plane pokes through collision (sturdy-bassoon#103).
        // The camera keeps its eye ~1 unit off whatever it collided with, but the near plane is a
        // rectangle zNear in front of the eye, and its corners reach much further - so a wall or
        // ceiling can be "not touched" by the eye yet cut by the near plane, which draws as a
        // see-through wall. hits = how many of the eye->corner (and eye->centre) segments cross a
        // poly; clear = distance to the nearest poly in any of 26 directions, and which one.
        Camera* camera = GET_ACTIVE_CAM(gPlayState);
        CollisionContext* colCtx = &gPlayState->colCtx;
        const View& view = gPlayState->view;
        Vec3f eye = camera->eye;
        Vec3f fwd = { camera->at.x - eye.x, camera->at.y - eye.y, camera->at.z - eye.z };
        f32 len = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
        if (len < 0.001f) {
            if (output) {
                *output += "camclear: eye and at coincide";
            }
            return 1;
        }
        fwd.x /= len;
        fwd.y /= len;
        fwd.z /= len;
        // right = fwd x worldUp, up = right x fwd
        Vec3f right = { -fwd.z, 0.0f, fwd.x };
        f32 rlen = std::sqrt(right.x * right.x + right.z * right.z);
        if (rlen < 0.001f) {
            right = { 1.0f, 0.0f, 0.0f };
        } else {
            right.x /= rlen;
            right.z /= rlen;
        }
        Vec3f up = { right.y * fwd.z - right.z * fwd.y, right.z * fwd.x - right.x * fwd.z,
                     right.x * fwd.y - right.y * fwd.x };
        f32 aspect = OTRGetAspectRatio();
        f32 halfH = view.zNear * static_cast<f32>(std::tan(view.fovy * 0.5f * (M_PI / 180.0f)));
        f32 halfW = halfH * aspect;
        // Distance from the eye to the first poly on the segment eye->to, or -1 if nothing is hit.
        auto hitDistance = [&](Vec3f to) -> f32 {
            Vec3f hit;
            CollisionPoly* poly = nullptr;
            s32 bgId;
            if (!BgCheck_AnyLineTest3(colCtx, &eye, &to, &hit, &poly, 1, 1, 1, 0, &bgId)) {
                return -1.0f;
            }
            return std::sqrt(SQ(hit.x - eye.x) + SQ(hit.y - eye.y) + SQ(hit.z - eye.z));
        };
        static const f32 kCorners[5][2] = { { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, -1 }, { 0, 0 } };
        static const char* kCornerNames[5] = { "tl", "tr", "bl", "br", "c" };
        int hits = 0;
        f32 hitMin = 1e9f;
        std::string hitNames;
        for (int i = 0; i < 5; i++) {
            f32 sx = halfW * kCorners[i][0];
            f32 sy = halfH * kCorners[i][1];
            Vec3f corner = { eye.x + fwd.x * view.zNear + right.x * sx + up.x * sy,
                             eye.y + fwd.y * view.zNear + right.y * sx + up.y * sy,
                             eye.z + fwd.z * view.zNear + right.z * sx + up.z * sy };
            f32 d = hitDistance(corner);
            if (d >= 0.0f) {
                hits++;
                hitNames += (hitNames.empty() ? "" : ",") + std::string(kCornerNames[i]);
                hitMin = std::min(hitMin, d);
            }
        }
        const f32 kClearRadius = 32.0f;
        f32 clear = kClearRadius;
        int clearDir[3] = { 0, 0, 0 };
        for (int dx = -1; dx <= 1; dx++) {
            for (int dy = -1; dy <= 1; dy++) {
                for (int dz = -1; dz <= 1; dz++) {
                    if (dx == 0 && dy == 0 && dz == 0) {
                        continue;
                    }
                    f32 n = std::sqrt((f32)(dx * dx + dy * dy + dz * dz));
                    Vec3f to = { eye.x + kClearRadius * dx / n, eye.y + kClearRadius * dy / n,
                                 eye.z + kClearRadius * dz / n };
                    f32 d = hitDistance(to);
                    if (d >= 0.0f && d < clear) {
                        clear = d;
                        clearDir[0] = dx;
                        clearDir[1] = dy;
                        clearDir[2] = dz;
                    }
                }
            }
        }
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "camclear eye=%.1f,%.1f,%.1f znear=%.1f fovy=%.1f aspect=%.2f near_hits=%d/5%s%s "
                      "hit_min=%.1f clear=%.1f clear_dir=%d,%d,%d",
                      eye.x, eye.y, eye.z, view.zNear, view.fovy, aspect, hits, hits ? " at=" : "",
                      hitNames.c_str(), hits ? hitMin : -1.0f, clear, clearDir[0], clearDir[1], clearDir[2]);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // One engine line test between two points, as a given kind of caller runs it
    // (sturdy-bassoon#145). Each kind skips a different set of polys by their exclusion flags, which
    // is the whole of what a carved wall's projectile layer relies on: `projectile` is what an arrow,
    // seed or thrown nut flies on, `entity` what Link's probes use, `hookshot` and `boomerang` theirs,
    // `camera` what the camera's line tests use, and `any` skips nothing. All four take the arrow's
    // own arguments - walls, floors and ceilings, front faces only - so they differ only in the flags.
    // flags= is the hit poly's xpFlags (1 camera, 2 entity, 4 projectiles).
    if (args.size() >= 2 && args[1] == "ray") {
        Vec3f a;
        Vec3f b;
        if (args.size() < 9 || !ParseFloat(args[3], &a.x) || !ParseFloat(args[4], &a.y) || !ParseFloat(args[5], &a.z) ||
            !ParseFloat(args[6], &b.x) || !ParseFloat(args[7], &b.y) || !ParseFloat(args[8], &b.z)) {
            if (output) {
                *output += "ray needs <projectile|entity|hookshot|boomerang|camera|any> x0 y0 z0 x1 y1 z1";
            }
            return 1;
        }
        CollisionContext* colCtx = &gPlayState->colCtx;
        Vec3f hit;
        CollisionPoly* poly = nullptr;
        s32 bgId = BGCHECK_SCENE;
        s32 found;
        const std::string& kind = args[2];
        if (kind == "projectile") {
            found = BgCheck_ProjectileLineTest(colCtx, &a, &b, &hit, &poly, 1, 1, 1, 1, &bgId);
        } else if (kind == "entity") {
            found = BgCheck_EntityLineTest1(colCtx, &a, &b, &hit, &poly, 1, 1, 1, 1, &bgId);
        } else if (kind == "hookshot" || kind == "boomerang") {
            // Their own test (sturdy-bassoon#262): entity's, passing a boat's walls only Link meets.
            found = RsBoat_ShotLineTest(gPlayState, &a, &b, &hit, &poly, &bgId);
        } else if (kind == "camera") {
            found = BgCheck_CameraLineTest1(colCtx, &a, &b, &hit, &poly, 1, 1, 1, 1, &bgId);
        } else if (kind == "any") {
            found = BgCheck_AnyLineTest3(colCtx, &a, &b, &hit, &poly, 1, 1, 1, 1, &bgId);
        } else {
            if (output) {
                *output += "ray kind must be projectile, entity, hookshot, camera or any";
            }
            return 1;
        }
        char buf[256];
        if (found && poly != nullptr) {
            std::snprintf(buf, sizeof(buf), "ray kind=%s hit=1 at=%.1f,%.1f,%.1f dist=%.1f flags=%u ny=%.3f bg=%d",
                          kind.c_str(), hit.x, hit.y, hit.z,
                          std::sqrt(SQ(hit.x - a.x) + SQ(hit.y - a.y) + SQ(hit.z - a.z)),
                          (poly->flags_vIA >> COLPOLY_VTX_INDEX_BITS) & 7U, COLPOLY_GET_NORMAL(poly->normal.y),
                          static_cast<int>(bgId));
        } else {
            std::snprintf(buf, sizeof(buf), "ray kind=%s hit=0", kind.c_str());
        }
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    if (args.size() >= 2 && args[1] == "rooms") {
        // The scene's transition actors: where room boundaries are and which rooms they join.
        const TransitionActorContext& ctx = gPlayState->transiActorCtx;
        for (int i = 0; i < ctx.numActors; i++) {
            const TransitionActorEntry& t = ctx.list[i];
            char buf[160];
            std::snprintf(buf, sizeof(buf),
                          "transition idx=%d id=0x%04X rooms=%d,%d pos=%d,%d,%d rotY=%d params=0x%04X", i,
                          static_cast<unsigned>(t.id) & 0xFFFF, t.sides[0].room, t.sides[1].room, t.pos.x, t.pos.y,
                          t.pos.z, t.rotY, static_cast<unsigned>(t.params) & 0xFFFF);
            WriteMarker(buf);
        }
        if (output) {
            *output += std::to_string(ctx.numActors) + " transition actors in room list; see transition markers";
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "time") {
        static const std::vector<std::pair<const char*, int32_t>> presets = {
            { "dawn", 0x4000 }, { "day", 0x8000 }, { "dusk", 0xC001 }, { "night", 0x0000 }
        };
        int32_t value = -1;
        for (const auto& [name, presetValue] : presets) {
            if (args[2] == name) {
                value = presetValue;
            }
        }
        if (value < 0 && !ParseU16(args[2], &value)) {
            if (output) {
                *output += "time needs dawn|day|dusk|night or a value in 0..65535 (0x-hex ok)";
            }
            return 1;
        }
        gSaveContext.skyboxTime = gSaveContext.dayTime = static_cast<u16>(value);
        // The same threshold Environment_Update re-derives nightFlag from every frame; set it here too so
        // anything reading IS_NIGHT this frame agrees with the new clock.
        gSaveContext.nightFlag = (gSaveContext.dayTime > 0xC000 || gSaveContext.dayTime < 0x4555) ? 1 : 0;
        return EmitState(output);
    }
    // An event flag (gSaveContext.eventChkInf), for a run that needs world state the debug save lacks -
    // EVENTCHKINF_RAISED_LAKE_HYLIA_WATER (0x69) refills adult Lake Hylia (sturdy-bassoon#257). A scene
    // reads most of these as it loads, so re-enter the scene after setting one.
    if (args.size() >= 3 && args[1] == "eventflag") {
        int32_t flag = -1;
        if (!ParseU16(args[2], &flag) || flag >= (int32_t)(ARRAY_COUNT(gSaveContext.eventChkInf) * 16) ||
            (args.size() >= 4 && args[3] != "on" && args[3] != "off")) {
            if (output) {
                *output += "eventflag needs a flag below eventChkInf's size (0x-hex ok), then on|off";
            }
            return 1;
        }
        if (args.size() >= 4) {
            if (args[3] == "on") {
                Flags_SetEventChkInf(flag);
            } else {
                Flags_UnsetEventChkInf(flag);
            }
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "eventflag flag=0x%X set=%d", flag, Flags_GetEventChkInf(flag) ? 1 : 0);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    if (args.size() >= 2 && args[1] == "sunssong") {
        // What Oceff_Spot does when the song's effect finishes: the next Interface_Update takes the song
        // from there, in place in a custom scene (rs/time/SunsSong.h, sturdy-bassoon#159) and by reload
        // elsewhere. Only the ocarina itself is skipped.
        if (!InNormalPlay()) {
            if (output) {
                *output += "sunssong needs normal play";
            }
            return 1;
        }
        gSaveContext.sunsSongState = SUNSSONG_START;
        if (output) {
            *output += "sunssong armed (sunsSongState=START); see rs_suns markers";
        }
        return 0;
    }
    if (args.size() >= 2 && args[1] == "display") {
        // The window against the frame the game renders into (sturdy-bassoon#139): a 4:3 frame in a 16:9
        // window is what the resolution settings decide, and a capture of the window cannot tell them apart.
        auto window = Ship::Context::GetRawInstance()->GetWindow();
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "display window=%ux%u render=%ux%u aspect=%.3f adv_res=%d adv_aspect=%g:%g low_res=%d",
                      window->GetWidth(), window->GetHeight(), OTRGetGameRenderWidth(), OTRGetGameRenderHeight(),
                      OTRGetAspectRatio(), CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".Enabled", 0),
                      CVarGetFloat(CVAR_PREFIX_ADVANCED_RESOLUTION ".AspectRatioX", 16.0f),
                      CVarGetFloat(CVAR_PREFIX_ADVANCED_RESOLUTION ".AspectRatioY", 9.0f),
                      CVarGetInteger(CVAR_LOW_RES_MODE, 0));
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "env" && args[2] == "lights") {
        // The scene's whole light-settings table, one "envlight" marker per entry, raw: near= keeps the
        // blend-rate bits above bit 9 that Environment_Update masks off. How a scene's storm settings
        // (8-11) were read out of vanilla to serve as custom scenes' default (sturdy-bassoon#164).
        const EnvironmentContext* env = &gPlayState->envCtx;
        for (u8 i = 0; i < env->numLightSettings; i++) {
            const EnvLightSettings* l = &env->lightSettingsList[i];
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                          "envlight i=%u amb=%u,%u,%u l1dir=%d,%d,%d l1=%u,%u,%u l2dir=%d,%d,%d l2=%u,%u,%u "
                          "fog=%u,%u,%u near=%d far=%d",
                          i, l->ambientColor[0], l->ambientColor[1], l->ambientColor[2], l->light1Dir[0],
                          l->light1Dir[1], l->light1Dir[2], l->light1Color[0], l->light1Color[1], l->light1Color[2],
                          l->light2Dir[0], l->light2Dir[1], l->light2Dir[2], l->light2Color[0], l->light2Color[1],
                          l->light2Color[2], l->fogColor[0], l->fogColor[1], l->fogColor[2], l->fogNear, l->fogFar);
            WriteMarker(buf);
        }
        if (output) {
            *output += "envlight markers: " + std::to_string(env->numLightSettings);
        }
        return 0;
    }
    if (args.size() >= 2 && args[1] == "env") {
        // The outdoor lighting's inputs and its output (sturdy-bassoon#164). Environment_Update blends two
        // light configs (cfg=from>to, weighted by blend=left/total while one is running); use= is the pair
        // it actually reads, after a config the scene has no settings for falls back to 0. Each config
        // blends two light settings by time of day: idx= lists the four it reads, and oob=1 says one is
        // past the scene's lights= - read from beyond its EnvLightSettings array. The Song of Storms asks
        // for config 2 (indices 8-11) through gloomy=/de=; rain= is its intensity target.
        EnvironmentContext* env = &gPlayState->envCtx;
        const LightContext* light = &gPlayState->lightCtx;
        const u8 use1F = Environment_UsableLightConfig(env, env->unk_1F);
        const u8 use20 = Environment_UsableLightConfig(env, env->unk_20);
        u8 idx[4];
        Environment_GetOutdoorLightPair(use1F, gSaveContext.skyboxTime, &idx[0], &idx[1]);
        Environment_GetOutdoorLightPair(use20, gSaveContext.skyboxTime, &idx[2], &idx[3]);
        // Only the outdoor path indexes by config; indoors reads unk_BD/unk_BE instead.
        const bool outdoorPath = !env->indoors && env->unk_BF == 0xFF;
        bool oob = false;
        for (u8 i : idx) {
            oob = oob || (outdoorPath && i >= env->numLightSettings);
        }
        char buf[384];
        std::snprintf(buf, sizeof(buf),
                      "env lights=%u indoors=%u cfg=%u>%u use=%u>%u blend=%u/%u idx=%u,%u>%u,%u oob=%d gloomy=%u de=%u "
                      "lightning=%u rain=%u weather=%u sky=%u>%u skybox=%u,%u amb=%u,%u,%u fog=%u,%u,%u near=%d "
                      "far=%d",
                      env->numLightSettings, env->indoors, env->unk_1F, env->unk_20, use1F, use20,
                      env->unk_21 ? env->unk_22 : 0,
                      env->unk_24, idx[0], idx[1], idx[2], idx[3], oob ? 1 : 0, env->gloomySkyMode, env->unk_DE,
                      env->lightningMode, env->unk_F2[0], gWeatherMode, env->unk_17, env->unk_18, env->skybox1Index,
                      env->skybox2Index, light->ambientColor[0], light->ambientColor[1], light->ambientColor[2],
                      light->fogColor[0], light->fogColor[1], light->fogColor[2], light->fogNear, light->fogFar);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "trace") {
        int32_t ticks = 0;
        if (!ParseInt(args[2], &ticks) || ticks < 0 || ticks > MAX_TRACE_TICKS) {
            if (output) {
                *output += "trace needs a tick count in 0.." + std::to_string(MAX_TRACE_TICKS) + " (0 cancels)";
            }
            return 1;
        }
        sTraceTicksLeft = ticks;
        if (output) {
            *output += "tracing " + std::to_string(ticks) + " ticks (pre/post markers per tick)";
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "octrace") {
        int32_t ticks = 0;
        if (!ParseInt(args[2], &ticks) || ticks < 0 || ticks > MAX_TRACE_TICKS) {
            if (output) {
                *output += "octrace needs a tick count in 0.." + std::to_string(MAX_TRACE_TICKS) + " (0 cancels)";
            }
            return 1;
        }
        sOcTraceTicksLeft = ticks;
        if (output) {
            *output += "ocarina-tracing " + std::to_string(ticks) + " ticks (one octrace marker per tick)";
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == "ocstall") {
        int32_t ms = 0;
        int32_t at = 0;
        if (args[2] == "off") {
            sOcStallMs = 0;
        } else if (args.size() >= 4 && ParseInt(args[2], &ms) && ms >= 1 && ms <= MAX_OCSTALL_MS &&
                   ParseInt(args[3], &at) && at >= 0 && at <= MAX_TRACE_TICKS) {
            sOcStallMs = ms;
            sOcStallAt = at;
        } else {
            if (output) {
                *output += "ocstall needs <ms 1.." + std::to_string(MAX_OCSTALL_MS) + "> <tick 0.." +
                           std::to_string(MAX_TRACE_TICKS) + ">, or off";
            }
            return 1;
        }
        if (output) {
            *output += sOcStallMs > 0 ? "ocstall armed: " + std::to_string(ms) + " ms at playback tick " +
                                            std::to_string(at)
                                      : std::string("ocstall off");
        }
        return 0;
    }
    // Scene entry is either plain or a cutscene entry, and the two want different letterbox
    // behaviour (sturdy-bassoon#43) - but every entrance cutscene in sEntranceCutsceneTable is
    // gated on an EventChkInf flag the debug save already has set, so no console warp can reach
    // one. Play_Init reads nextCutsceneIndex into cutsceneIndex and treats >= 0xFFF0 as "this
    // entry is a cutscene", which is the switch this writes. Deliberately not gated on
    // InNormalPlay - it only touches the save context, and applies to the next load either way.
    if (args.size() >= 3 && args[1] == "cutscene") {
        if (args[2] == "off") {
            // Both halves. nextCutsceneIndex is the queue Play_Init reads - but a cutscene left
            // early (warping out of one) never clears cutsceneIndex, and Play_Init would still
            // read that as a cutscene entry on the next load.
            gSaveContext.nextCutsceneIndex = CUTSCENE_INDEX_NONE;
            gSaveContext.cutsceneIndex = 0;
            if (output) {
                *output += "next scene load enters plain";
            }
            return 0;
        }
        int32_t index = 0;
        if (!ParseU16(args[2], &index) || (index > CUTSCENE_LAYER_MAX && index < CUTSCENE_INDEX_FIRST)) {
            if (output) {
                *output += "cutscene needs a layer in 0..15, an index in 0xFFF0..0xFFFF, or off";
            }
            return 1;
        }
        if (index <= CUTSCENE_LAYER_MAX) {
            index += CUTSCENE_INDEX_FIRST;
        }
        gSaveContext.nextCutsceneIndex = static_cast<u16>(index);
        if (output) {
            *output += "next scene load enters with cutsceneIndex=" + Hex(index);
        }
        return 0;
    }
    // Fog-band / far-clip override (sturdy-bassoon#33 for draw cost, #144 for the look): lightCtx.fogFar
    // is both where fog saturates and the far plane Play_Draw builds the perspective from, so pulling it
    // in un-draws everything past it - the rasterization share of draw cost - while the submitted
    // display list stays identical. The same renderer as the human `fog` command; it replaces only the
    // fog, so the lights keep following time and weather. A scene load hands fog back.
    if (args.size() >= 2 && args[1] == "fog") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(DistanceFogConsole_Run, sub, "fog ", output, WriteMarker);
    }
    // One-shot, see sKeepInput: arm it before the walk that crosses the load.
    if (args.size() >= 2 && args[1] == "keepinput") {
        if (args.size() >= 3) {
            if (args[2] != "on" && args[2] != "off") {
                if (output) {
                    *output += "keepinput needs on|off, or nothing to report";
                }
                return 1;
            }
            sKeepInput = args[2] == "on";
        }
        const std::string line = std::string("keepinput armed=") + (sKeepInput ? "1" : "0");
        WriteMarker(line);
        if (output) {
            *output += line;
        }
        return 0;
    }
    // Opt-in only, and it never outlives the scene: see sKaleidoInput. The stock rule - a frame counts
    // only while Player reads it - is what stops a walk from being eaten by a pause; this lifts it for
    // runs that mean to drive the pause itself.
    if (args.size() >= 2 && args[1] == "kaleidoinput") {
        if (args.size() >= 3) {
            if (args[2] != "on" && args[2] != "off") {
                if (output) {
                    *output += "kaleidoinput needs on|off, or nothing to report";
                }
                return 1;
            }
            sKaleidoInput = args[2] == "on";
        }
        const std::string line = std::string("kaleidoinput on=") + (sKaleidoInput ? "1" : "0");
        WriteMarker(line);
        if (output) {
            *output += line;
        }
        return 0;
    }
    // The CVar only: OTRGlobals notices the change at the end of the next frame and does the swap itself
    // (SetAltAssetsEnabled, gfx_texture_cache_clear, skeleton patch), exactly as for the menu checkbox.
    if (args.size() >= 2 && args[1] == "altassets") {
        if (args.size() >= 3) {
            if (args[2] != "on" && args[2] != "off") {
                if (output) {
                    *output += "altassets needs on|off, or nothing to report";
                }
                return 1;
            }
            CVarSetInteger(CVAR_SETTING("AltAssets"), args[2] == "on" ? 1 : 0);
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "altassets cvar=%d live=%d", CVarGetInteger(CVAR_SETTING("AltAssets"), 1),
                      ResourceMgr_IsAltAssetsEnabled() ? 1 : 0);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Distance-tiered actor updating (sturdy-bassoon#6 Exp 2). A console subcommand rather than a
    // CVar or a rebuild, so every tier configuration can be A/B'd inside one game session against
    // one scene load - which is the only way the differences here (tenths of a millisecond on
    // Release) are measurable at all. "off" restores the vanilla path exactly.
    //
    //   agenttest tiers <near> <mid> <n> [mitb] [drawcull]
    //
    // near/mid are XZ world-unit radii (near = full update, near..mid = update every nth frame
    // staggered per actor, beyond mid = skipped); n is that period. mitb arms mitigation (b): the
    // shared SkelAnime and velocity-integration paths scale by the skipped-tick count so throttled
    // vanilla actors keep wall-clock-correct speed. drawcull additionally skips the per-actor
    // draw-pass work beyond the mid radius, which is a different cost from anything in
    // Actor_UpdateAll and is measured separately.
    if (args.size() >= 2 && args[1] == "tiers") {
        if (args.size() >= 3 && args[2] == "off") {
            ActorTiers_Disable();
            WriteMarker(ActorTiers_Describe());
            if (output) {
                *output += ActorTiers_Describe();
            }
            return 0;
        }
        float nearRadius = 0.0f;
        float midRadius = 0.0f;
        int32_t period = 0;
        int32_t mitigateB = 0;
        int32_t drawCull = 0;
        if (args.size() < 5 || !ParseFloat(args[2], &nearRadius) || !ParseFloat(args[3], &midRadius) ||
            !ParseInt(args[4], &period) || !ParseIntArg(args, 5, 0, &mitigateB) ||
            !ParseIntArg(args, 6, 0, &drawCull) || ActorTiers_Configure(nearRadius, midRadius, period, mitigateB,
                                                                       drawCull) != 0) {
            if (output) {
                *output += "tiers needs <near radius> <mid radius> <n 1..60> [mitb 0|1] [drawcull 0|1], "
                           "with mid >= near >= 0; or off";
            }
            return 1;
        }
        WriteMarker(ActorTiers_Describe());
        if (output) {
            *output += ActorTiers_Describe();
        }
        return 0;
    }
    // Distance-based room selection (sturdy-bassoon#6 Exp 4). Same reasoning as `tiers`: a console
    // subcommand rather than a CVar or a rebuild, so both triggers can be walked in one session
    // against one scene load. While armed, En_Holl's planes stand down (see EnHoll_Update), so this
    // is an either/or rather than a both.
    //
    //   agenttest roomdist [hysteresis] | off
    //
    // hysteresis is how much closer (world units) the candidate room's centre must be before the
    // change is taken; the switch then lands hysteresis/2 units past the boundary. Default 0 is the
    // naive nearest-centre rule, which is the configuration worth measuring for flapping first.
    if (args.size() >= 2 && args[1] == "roomdist") {
        if (args.size() >= 3 && args[2] == "off") {
            RoomDist_Disable();
            WriteMarker(RoomDist_Describe());
            if (output) {
                *output += RoomDist_Describe();
            }
            return 0;
        }
        if (!InNormalPlay()) {
            if (output) {
                *output += "no scene loaded";
            }
            return 1;
        }
        float hysteresis = 0.0f;
        if ((args.size() >= 3 && !ParseFloat(args[2], &hysteresis)) || hysteresis < 0.0f) {
            if (output) {
                *output += "roomdist needs an optional non-negative hysteresis in world units, or off";
            }
            return 1;
        }
        const int32_t rc = RoomDist_Configure(hysteresis);
        if (rc != 0) {
            if (output) {
                *output += rc == 2 ? "roomdist needs a scene whose room count is a perfect square (it derives "
                                     "an NxN grid of room centres from the collision bounds)"
                                   : "roomdist could not be armed";
            }
            return 1;
        }
        WriteMarker(RoomDist_Describe());
        if (output) {
            *output += RoomDist_Describe();
        }
        return 0;
    }
    // Reads or writes one scene's saved flag word. The point is `sceneFlags` itself: it is indexed
    // straight by scene id with no bounds check anywhere in the engine, so it silently ran off its
    // own end once custom scenes pushed the table past 124 entries (sturdy-bassoon#30). Nothing
    // else can observe these - they are not console-readable and the only in-game way to move one
    // is to open a chest - so a save round-trip cannot be tested without this.
    if (args.size() >= 3 && args[1] == "sceneflag") {
        uint32_t sceneId = 0;
        if (!ParseU32(args[2], &sceneId) || sceneId >= ARRAY_COUNT(gSaveContext.sceneFlags)) {
            if (output) {
                *output += "sceneflag needs a scene id in 0.." +
                           std::to_string(ARRAY_COUNT(gSaveContext.sceneFlags) - 1) + " (0x-hex ok)";
            }
            return 1;
        }
        SavedSceneFlags* flags = &gSaveContext.sceneFlags[sceneId];
        if (args.size() >= 4) {
            uint32_t value = 0;
            if (!ParseU32(args[3], &value)) {
                if (output) {
                    *output += "sceneflag value must be in 0..0xFFFFFFFF (0x-hex ok)";
                }
                return 1;
            }
            flags->chest = value;
            flags->swch = value;
        }
        char buf[128];
        std::snprintf(buf, sizeof(buf), "sceneflag scene=0x%X chest=0x%08X swch=0x%08X slots=%d",
                      sceneId, flags->chest, flags->swch,
                      static_cast<int>(ARRAY_COUNT(gSaveContext.sceneFlags)));
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Reads or writes one project world flag (sturdy-bassoon#54). Same argument as sceneflag:
    // there are no custom actors yet, so nothing in-game can touch the store, and a save
    // round-trip cannot be demonstrated without a console-level probe.
    //   worldflag count        -> emits how many flags are set and the capacity
    //   worldflag <n>          -> reads flag n
    //   worldflag <n> <0|1>    -> clears/sets flag n, then reads it back through the real getter
    if (args.size() >= 3 && args[1] == "worldflag") {
        char buf[128];
        if (args[2] == "count") {
            std::snprintf(buf, sizeof(buf), "worldflag count=%d max=%d", WorldFlags_CountSet(), WORLD_FLAG_MAX);
            WriteMarker(buf);
            if (output) {
                *output += buf;
            }
            return 0;
        }
        int32_t flag = 0;
        if (!ParseInt(args[2], &flag) || flag < 0 || flag >= WORLD_FLAG_MAX) {
            if (output) {
                *output += "worldflag needs `count` or a flag in 0.." + std::to_string(WORLD_FLAG_MAX - 1);
            }
            return 1;
        }
        if (args.size() >= 4) {
            int32_t value = 0;
            if (!ParseInt(args[3], &value) || (value != 0 && value != 1)) {
                if (output) {
                    *output += "worldflag value must be 0 or 1";
                }
                return 1;
            }
            if (value) {
                Flags_SetWorldFlag(flag);
            } else {
                Flags_UnsetWorldFlag(flag);
            }
        }
        std::snprintf(buf, sizeof(buf), "worldflag flag=%d value=%d max=%d", flag, Flags_GetWorldFlag(flag) ? 1 : 0,
                      WORLD_FLAG_MAX);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Reads or writes one entry of the project quest store (sturdy-bassoon#58 P0). Store-level only:
    // there are no quest definitions yet, so this is the console-level probe that lets the save
    // round-trip be demonstrated, exactly as `worldflag` was for #54. P1's `agenttest quest ...`
    // markers are the definition-aware surface; this one stays raw on purpose.
    //   queststore count                 -> touched-entry count and the capacity/bands
    //   queststore <id>                  -> reads status + step mask for quest id
    //   queststore <id> <status> <mask>  -> writes both (mask accepts 0x hex), reads back via getters
    if (args.size() >= 3 && args[1] == "queststore") {
        char buf[160];
        if (args[2] == "count") {
            std::snprintf(buf, sizeof(buf), "queststore touched=%d max=%d debug_first=%d", QuestStore_CountTouched(),
                          QUEST_MAX, QUEST_ID_DEBUG_FIRST);
            WriteMarker(buf);
            if (output) {
                *output += buf;
            }
            return 0;
        }
        int32_t questId = 0;
        if (!ParseInt(args[2], &questId) || !QUEST_ID_IS_VALID(questId)) {
            if (output) {
                *output += "queststore needs `count` or a quest id in 0.." + std::to_string(QUEST_MAX - 1);
            }
            return 1;
        }
        if (args.size() >= 4) {
            int32_t status = 0;
            uint32_t mask = 0;
            if (args.size() < 5 || !ParseInt(args[3], &status) || status < 0 || status >= QUEST_STATUS_COUNT ||
                !ParseU32(args[4], &mask)) {
                if (output) {
                    *output += "queststore <id> <status 0.." + std::to_string(QUEST_STATUS_COUNT - 1) +
                               "> <stepMask, 0x hex ok>";
                }
                return 1;
            }
            QuestStore_SetStatus(questId, status);
            QuestStore_SetStepMask(questId, mask);
        }
        std::snprintf(buf, sizeof(buf), "queststore id=%d status=%d steps=0x%08X tier=%s", questId,
                      QuestStore_GetStatus(questId), QuestStore_GetStepMask(questId),
                      Quest_TierName(QUEST_ID_TIER(questId)));
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Evaluates one predicate from the vocabulary against the live stores (sturdy-bassoon#58 P0),
    // so the vocabulary can be proven in-game before any quest, NPC or journal uses them.
    //   questpred <kind> <a> <b> <negate>   kind: 0 Always, 1 QuestStatusIs, 2 QuestStepSet,
    //                                             3 WorldFlagSet, 4 AllStepsSet (P2),
    //                                             5 QuestPrereqsMet (P3)
    // AllStepsSet is the one kind whose `a` can be in range and still name a quest this build does
    // not define; it answers 0 quietly in that case, so the probe cannot assert on any input.
    if (args.size() >= 6 && args[1] == "questpred") {
        int32_t kind = 0;
        int32_t a = 0;
        int32_t b = 0;
        int32_t negate = 0;
        if (!ParseInt(args[2], &kind) || kind < 0 || kind >= QUEST_PRED_KIND_COUNT || !ParseInt(args[3], &a) ||
            !ParseInt(args[4], &b) || !ParseInt(args[5], &negate) || (negate != 0 && negate != 1)) {
            if (output) {
                *output += "questpred <kind 0.." + std::to_string(QUEST_PRED_KIND_COUNT - 1) + "> <a> <b> <negate 0|1>";
            }
            return 1;
        }
        QuestPredicate pred = { static_cast<QuestPredicateKind>(kind), a, b, static_cast<uint8_t>(negate) };
        char desc[96];
        QuestPredicate_Describe(&pred, desc, sizeof(desc));
        char buf[160];
        std::snprintf(buf, sizeof(buf), "questpred %s value=%d", desc, QuestPredicate_Eval(&pred));
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Writes gSaveContext to Save/file<n+1>.sav. In normal play this only happens at a save point
    // or an owl statue, neither of which an agent can reach - and a save that is never written
    // cannot be shown to round-trip.
    //
    // The file number is explicit rather than defaulting to gSaveContext.fileNum, which the boot
    // sequence leaves at 0xFF - and SaveManager::SaveSection returns silently for 0xFF and 0xFE
    // (debug save and boss rush), so defaulting would make this a no-op that reports success.
    //
    // The range is the save menu's three slots. Anything higher writes the .sav fine and then
    // asserts in SaveFileThreaded's InitMeta, which indexes `fileMetaInfo` - a
    // std::array<SaveFileMetaInfo, MaxFiles> - by the same number. Refused here so the message says
    // so, rather than surfacing as "array subscript out of range" from inside <array>.
    //
    // The write is threaded, so the file appears shortly after this returns rather than during it.
    if (args.size() >= 3 && args[1] == "save") {
        uint32_t fileNum = 0;
        if (!ParseU32(args[2], &fileNum) || fileNum >= SaveManager::MaxFiles) {
            if (output) {
                *output += "save needs a file number in 0.." + std::to_string(SaveManager::MaxFiles - 1) +
                           " - the save menu's slots, and what SaveManager::fileMetaInfo is sized for. "
                           "File n is written to Save/file<n+1>.sav";
            }
            return 1;
        }
        SaveManager::Instance->SaveFile(static_cast<int>(fileNum));
        char buf[128];
        std::snprintf(buf, sizeof(buf), "saving fileNum=%u -> Save/file%u.sav slots=%d (threaded)", fileNum,
                      fileNum + 1, static_cast<int>(ARRAY_COUNT(gSaveContext.sceneFlags)));
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // Reads a .sav back into gSaveContext, so `sceneflag` can observe what actually survived the
    // round trip. This is the deserialisation half only - it does not reload the scene, which is
    // what makes it usable mid-run.
    if (args.size() >= 3 && args[1] == "loadsave") {
        uint32_t fileNum = 0;
        if (!ParseU32(args[2], &fileNum) || fileNum >= SaveManager::MaxFiles) {
            if (output) {
                *output += "loadsave needs a file number in 0.." + std::to_string(SaveManager::MaxFiles - 1) +
                           ", reading Save/file<n+1>.sav";
            }
            return 1;
        }
        if (!std::filesystem::exists(Ship::Context::GetPathRelativeToAppDirectory("Save") + "/file" +
                                     std::to_string(fileNum + 1) + ".sav")) {
            if (output) {
                *output += "no Save/file" + std::to_string(fileNum + 1) + ".sav to load";
            }
            return 1;
        }
        // `loadsave <n> open` opens it as the file select does (Sram_OpenSave, then the OnLoadGame hooks), so `entrance=` is where the file
        // would start. The session keeps its own file number either way.
        int32_t startsAt = -1;
        if (args.size() >= 4 && args[3] == "open") {
            const int32_t was = gSaveContext.fileNum;
            gSaveContext.fileNum = static_cast<int32_t>(fileNum);
            Sram_OpenSave();
            GameInteractor_ExecuteOnLoadGame(gSaveContext.fileNum);
            gSaveContext.fileNum = was;
            startsAt = gSaveContext.entranceIndex;
        } else {
            SaveManager::Instance->LoadFile(static_cast<int>(fileNum));
        }
        char buf[128];
        std::snprintf(buf, sizeof(buf), "loaded fileNum=%u slots=%d entrance=0x%X", fileNum,
                      static_cast<int>(ARRAY_COUNT(gSaveContext.sceneFlags)), startsAt);
        WriteMarker(buf);
        if (output) {
            *output += buf;
        }
        return 0;
    }
    // The definition-aware quest surface (sturdy-bassoon#58 P1 / D18). Same parser and renderer as
    // the human `quest` console command - QuestConsole_Run - so the two cannot drift; the only
    // difference is the sink: every line becomes its own `quest <line>` marker (greppable), and the
    // lines are also joined into `out=` with " | ". rc is 0 only when the operation succeeded, so a
    // refused write (prereq_unmet, order_violation, already_complete ...) is rc=1 on every tier -
    // pre-validated through the Quest_Check* calls, never via an assert.
    if (args.size() >= 3 && args[1] == "quest") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(QuestConsole_Run, sub, "quest ", output, WriteMarker);
    }
    // The zone music director's surface (sturdy-bassoon#90 P0). Same parser and renderer as the
    // human `rsmusic` console command - MusicConsole_Run - so the two cannot drift; the only
    // difference is the sink: every line becomes its own `rs_music <line>` marker.
    // `>= 2`, not `>= 3`: a bare `agenttest music` reaches the renderer with no subcommand and
    // gets the status report, where the other three fall through to the usage line. Deliberate,
    // and asserted by the #113 capture.
    if (args.size() >= 2 && args[1] == "music") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(MusicConsole_Run, sub, "rs_music ", output, WriteMarker);
    }
    // The NPC dialogue surface (sturdy-bassoon#58 P3 / D18). Same arrangement as `quest` above:
    // one implementation (RsNpcConsole_Run) behind two sinks, so the human command and the agent
    // markers cannot drift. Read-only - nothing here writes quest or world state; picking a
    // dialogue option is what writes, and only an actor in a real conversation does that.
    if (args.size() >= 3 && args[1] == "npc") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsNpcConsole_Run, sub, "npc ", output, WriteMarker);
    }
    // The text files behind `{text:key}` (sturdy-bassoon#170). Same arrangement as `region` below.
    if (args.size() >= 3 && args[1] == "rstext") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsTextConsole_Run, sub, "rs_text ", output, WriteMarker);
    }
    // The region setting's surface (sturdy-bassoon#94). Same arrangement as `quest` and `npc`
    // above: one implementation (RsRegionConsole_Run) behind two sinks, so the human `region`
    // command and the agent markers cannot drift. This is the leg that makes the substitution
    // assertable - `agenttest region set us` then `agenttest npc resolve <npc>` prints the US
    // label, because the console prints the COMPOSED body rather than the definition string.
    // The one bridge whose '%' doubling is not hypothetical: `region expand` takes arbitrary
    // typed text and prints a transformation of it.
    if (args.size() >= 3 && args[1] == "region") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsRegionConsole_Run, sub, "rs_region ", output, WriteMarker);
    }
    // RS gear (sturdy-bassoon#340): what he owns and which button, then how it is drawn. `>= 2`, so a bare
    // `agenttest gear` is the list and a bare `agenttest wield` the status read.
    if (args.size() >= 2 && args[1] == "gear") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsGearConsole_Run, sub, "rs_gear ", output, WriteMarker);
    }
    if (args.size() >= 2 && args[1] == "wield") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsWieldConsole_Run, sub, "rs_wield ", output, WriteMarker);
    }
    // The world map image (sturdy-bassoon#298): its size, the storey layer drawn and Link's pixel. `>= 2`, so a
    // bare `agenttest worldmap` is the status read.
    if (args.size() >= 2 && args[1] == "worldmap") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsWorldMapConsole_Run, sub, "rs_worldmap ", output, WriteMarker);
    }
    // RS interface sprites (sturdy-bassoon#297): the debug draw of mods/rs-sprites.o2r by token. `>= 2`, so a bare
    // `agenttest rssprite` is the status read.
    if (args.size() >= 2 && args[1] == "rssprite") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsSpritesConsole_Run, sub, "rs_sprite ", output, WriteMarker);
    }
    // The round HUD minimap in RS scenes (sturdy-bassoon#306). `>= 2`: a bare `agenttest minimap` is the status.
    if (args.size() >= 2 && args[1] == "minimap") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsMinimapConsole_Run, sub, "rs_minimap ", output, WriteMarker);
    }
    // Our dungeons (Dungeons.h): `rs_dungeon op=...`, their keys, items and flags; a bare `agenttest dungeon` is the status.
    if (args.size() >= 2 && args[1] == "dungeon") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsDungeonConsole_Run, sub, "rs_dungeon ", output, WriteMarker);
    }
    // The map of the one Link is in: `rs_dungeonmap op=...`; a bare `agenttest dungeonmap` is the status.
    if (args.size() >= 2 && args[1] == "dungeonmap") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsDungeonMapConsole_Run, sub, "rs_dungeonmap ", output, WriteMarker);
    }
    // The world context and the scene picker (sturdy-bassoon#173 F5). The same prefix as the context's
    // own event markers: `rs_worldctx op=...` answers a question, `rs_worldctx event=...` is a change.
    if (args.size() >= 3 && args[1] == "worldctx") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsWorldConsole_Run, sub, "rs_worldctx ", output, WriteMarker);
    }
    // Swim stamina (sturdy-bassoon#257). `rs_swim op=...` answers, `rs_swim event=...` (SwimStamina.cpp)
    // is the budget running out, the respawn and the refuge changing.
    if (args.size() >= 3 && args[1] == "swim") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsSwimConsole_Run, sub, "rs_swim ", output, WriteMarker);
    }
    // Staircases (sturdy-bassoon#147). Same prefix as the move's own event markers, which is
    // deliberate: `rs_stairs op=…` is an answer to a question, `rs_stairs stair=<n> event=…` is the
    // move reporting itself, and a run greps the one it is waiting for.
    if (args.size() >= 3 && args[1] == "stairs") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsStairConsole_Run, sub, "rs_stairs ", output, WriteMarker);
    }
    // Interactive props (sturdy-bassoon#183). Same prefix as the triggers' own event markers, for the
    // stairs' reason: `rs_interaction op=...` is an answer, `rs_interaction id=<n> event=...` is a
    // trigger or the textbox hook reporting itself.
    if (args.size() >= 3 && args[1] == "interaction") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsInteractionConsole_Run, sub, "rs_interaction ", output, WriteMarker);
    }
    // The sailing prototype's boats (sturdy-bassoon#256). Same prefix as the boats' own event markers, for the
    // interaction's reason: `rs_boat boat idx=...` is an answer, `rs_boat event=...` a boat reporting.
    if (args.size() >= 3 && args[1] == "boat") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsBoatConsole_Run, sub, "rs_boat ", output, WriteMarker);
    }
    // RS NPCs on limbs (sturdy-bassoon#321): how each moves, and the blend override.
    if (args.size() >= 3 && args[1] == "rsnpc") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsNpcModelConsole_Run, sub, "rs_npc ", output, WriteMarker);
    }
    // The inventory (sturdy-bassoon#286). Same prefix as its own event markers, the boats' arrangement:
    // `rs_items item token=...` is an answer, `rs_items event=...` a gain or a take reporting.
    if (args.size() >= 3 && args[1] == "items") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsItemsConsole_Run, sub, "rs_items ", output, WriteMarker);
    }
    // The balloon prototype (sturdy-bassoon#274), the boats' arrangement: `rs_balloon balloon idx=...` is an
    // answer, `rs_balloon event=...` a balloon reporting.
    if (args.size() >= 3 && args[1] == "balloon") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsBalloonConsole_Run, sub, "rs_balloon ", output, WriteMarker);
    }
    // The Barracuda Trial (sturdy-bassoon#289), the boats' arrangement: `rs_trial op=...` is an answer,
    // `rs_trial event=...` the trial reporting.
    if (args.size() >= 3 && args[1] == "trial") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsTrialConsole_Run, sub, "rs_trial ", output, WriteMarker);
    }
    // RS torch fires (sturdy-bassoon#232). Same prefix as the fires' own event markers, for the
    // interaction's reason: `rs_fire fire idx=...` is an answer, `rs_fire event=...` a fire reporting.
    if (args.size() >= 3 && args[1] == "rsfire") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsFireConsole_Run, sub, "rs_fire ", output, WriteMarker);
    }
    // The area ambience experiment (sturdy-bassoon#275). `>= 2`, as `music`: a bare
    // `agenttest rsambience` is the status read.
    if (args.size() >= 2 && args[1] == "rsambience") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsAmbienceConsole_Run, sub, "rs_ambience ", output, WriteMarker);
    }
    if (args.size() >= 3 && args[1] == "animprop") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        // The session sink: `pick` holds for this session only, never saved (#204 C4b).
        return ConsoleSink::RunToMarkers(RsAnimPropConsole_RunSession, sub, "rs_animprop ", output, WriteMarker);
    }
    if (args.size() >= 3 && args[1] == "cropfield") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsCropFieldConsole_Run, sub, "rs_cropfield ", output, WriteMarker);
    }
    // >= 2: a bare `agenttest lights` is `status` (#233).
    if (args.size() >= 2 && args[1] == "lights") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(LightsConsole_Run, sub, "lights ", output, WriteMarker);
    }
    // >= 2: a bare `agenttest graph` is `status` (#247).
    if (args.size() >= 2 && args[1] == "graph") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(GraphConsole_Run, sub, "graph ", output, WriteMarker);
    }
    // Step warps (sturdy-bassoon#154). Same prefix as the tiles' own event markers, for the stairs'
    // reason: `rs_warp op=…` is an answer, `rs_warp tile=<n> event=…` is a tile reporting itself.
    if (args.size() >= 3 && args[1] == "warps") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsWarpConsole_Run, sub, "rs_warp ", output, WriteMarker);
    }
    // The mod-owned pause interface (sturdy-bassoon#111). Same arrangement again: one
    // implementation (RsMenuConsole_Run) behind two sinks. This one carries more weight than the
    // others, because a full-screen menu has no gameplay side effect for a run to observe - without
    // `rs_menu op=dump …` the only evidence available is a screenshot, which cannot say which page
    // the ring is on, whether the world is actually frozen, or whether the trigger has a binding at
    // all.
    if (args.size() >= 3 && args[1] == "menu") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(RsMenuConsole_Run, sub, "rs_menu ", output, WriteMarker);
    }
    // The static bake's runtime switch (sturdy-bassoon#142). Same arrangement as `region` above: one
    // implementation (StaticBakeConsole_Run) behind two sinks. `>= 2`, like `music`: a bare
    // `agenttest staticbake` is the status report. This is the leg that makes a baked/interpreted
    // picture A/B possible inside one session - `staticbake off`, screenshot, `staticbake on`,
    // screenshot - with the camera and the time of day exactly where they were.
    if (args.size() >= 2 && args[1] == "staticbake") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(StaticBakeConsole_RunSession, sub, "staticbake ", output, WriteMarker);
    }
    // The Collision Viewer's climb colours (sturdy-bassoon#196). Same arrangement as `region`: one
    // renderer (ColViewerConsole_Run) behind the human `colview` command and these markers. `>= 2`: a
    // bare `agenttest colview` is the status report.
    if (args.size() >= 2 && args[1] == "colview") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(ColViewerConsole_Run, sub, "colview ", output, WriteMarker);
    }
    // The ImGui menu (sturdy-bassoon#163). Same arrangement as `region`: one renderer
    // (ImGuiProbeConsole_Run) behind the human `imgui` command and these markers. `>= 2`: a bare
    // `agenttest imgui` is the status report, which is also what arms the probe.
    if (args.size() >= 2 && args[1] == "imgui") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(ImGuiProbeConsole_Run, sub, "imgui ", output, WriteMarker);
    }
    // Mipmaps for the mod's own scene textures (sturdy-bassoon#146), the same arrangement: on/off
    // switch for the session only, so a with/without picture A/B happens at one camera.
    if (args.size() >= 2 && args[1] == "mipmaps") {
        const std::vector<std::string> sub(args.begin() + 2, args.end());
        return ConsoleSink::RunToMarkers(TextureMipsConsole_RunSession, sub, "mipmaps ", output, WriteMarker);
    }
    if (args.size() >= 2 && args[1] == "mark") {
        std::string text;
        for (size_t i = 2; i < args.size(); i++) {
            text += (i > 2 ? " " : "") + args[i];
        }
        WriteMarker("mark " + text);
        return 0;
    }
    if (output) {
        *output +=
            "usage: agenttest perf <ticks> | state | goto <x> <y> <z> [yaw] | "
            "walk <frames> [stick_x] [stick_y] [buttons] [at_frame] | walkyaw <frames> <yaw> [mag] | "
            "look <frames> [rx] [ry] | "
            "press <BUTTONS> [frames] | hold [<BUTTONS>|none] | ocarina <NOTES> [hold] [gap] | song <name> | stats | "
              "rooms | time <dawn|day|dusk|night|value> | eventflag <flag> [on|off] | sunssong | display | "
            "trace <ticks> | octrace <ticks> | ocstall <ms> <tick>|off | "
            "cutscene <index>|off | fog <near> <far> [r g b] [max=<m>]|world <start> <end> [r g b] [clip=<c>]|haze <H> <F>|status|off | tiers <near> <mid> <n> [mitb] [drawcull]|off | "
            "roomdist [hysteresis]|off | uncull | kill <actor> | framedetail [on|off] | lateread [on|off|status|trace <ticks>] | tickup [on|off|status]|[memo|cosm|hooks|dlist|npc|model|verify <0|1>]... | settle [status]|off|on [refresh]|verify [refresh] | standdown [status]|off|on [<collider> <update> <band>] | firec [status]|off|on|verify | "
              "benchspawn <actor> <n> [params] [dist] [cols] [spacing] [rotx] | benchcheck <actor> | benchnudge <actor> <dx> <dy> <dz> [vy] | sceneflag <sceneId> [value] | "
            "worldflag count|<n> [0|1] | "
            "queststore count|<id> [status mask] | questpred <kind> <a> <b> <negate> | "
              "quest list|dump <id>|start <id>|setstep <id> <n>|clearstep <id> <n>|check <id> <n>|complete <id>|"
              "journal <id|all> [runs]|parse <text...>|badcheck|overlay [on|off|all|<id>]|"
              "force <id>|reset <id>|debugwipe | "
              "npc list|dump <id>|resolve <id>|actors|badcheck | "
              "region get|set <uk|us>|toggle|expand <text...>|overlay [on|off] | "
              "rstext status|list [prefix]|get <key>|reload | "
              "gear [list]|give <token>|take <token>|equip <token> [b|cleft|cdown|cright]|unequip <token>|arrows [<count>|capacity <n>|tier <n>|drop <count>|roll <drop> <times>]|"
              "icon [reload [token]|watch on|off] | "
              "wield [status]|roll carried|aimed|drawn|string <degrees>|roll list|stretch <percent>|bend <degrees>|slim <percent>|lean <degrees>|left <units>|arrow <units> | "
              "worldctx get|set <unset|solo|0xNN>|pick <map>|scenes <map> | "
              "worldmap [status]|storey ground|all|current|below|debug off|whole|link|block <w> <h>|pixel <x> <z> | "
              "rssprite [status]|info <token>|show <token> <x> <y> [<w> [<h>]]|layout|filter bilerp|point|"
              "blend xlu|cutout|panel on|off|clear | "
              "minimap [status]|icons|mode north|rotate|radius <tiles>|default|filter bilerp|point|snap on|off|"
              "walls image|lines|wallwidth <n>|default|diagwidth <n>|default|diagstrength <percent>|default|"
              "walledge crisp|soft | "
              "swim status|on|off|length <s>|default|budget <ticks>|drown|refuge here|clear|points | "
              "stairs list|dump <id>|menu <id> <row>|where|go <id> <row>|status|fade [ticks|default]|"
              "bump [on|off|default|hold <ticks|default>]|actors|badcheck | "
              "warps list|dump|where|status|badcheck | "
              "interaction status|list|describe <id>|badcheck|spawn <id> <n> [dist] [cols] [spacing]|clear | "
              "boat list|spawn [<x> <z> [<yaw>]]|probe <x> <z>|water <x0> <z0> <x1> <z1> <y>|water clear|board [<idx>]|helm on|off [<idx>]|drive <t> <turn> <ticks>|"
              "lakehylia [on|off]|lakelevel [full|drained]|cam [..]|hud [on|off]|cull [on|off]|clear | "
              "rsnpc status|blend [on|off|default]|fade [<s>|default]|play <idx|all> <name>|palette [on|off]|"
              "mtx [on|off|verify|room <slots>|room default] | "
              "balloon list|spawn [<x> <z> [<yaw> [<height>]]]|board [<idx>]|controls on|off [<idx>]|"
              "drive <t> <turn> <lift> <ticks>|tune [..]|cam [..]|abandon [..]|field [on|off]|clear | "
              "items list|give <item> [n]|take <item> [n]|set <item> <n>|reset|float <item> [n]|"
              "spawn <item> [n] [once <flag>]|hud [on|off]|groundcount [on|off] | "
              "trial status|start <swordfish|shark|marlin>|reset|crates|goto <0-35> | "
              "rsfire list|pool|distance [<n>|default]|glow [on|off|default] | "
              "rsambience [status]|on|off|max [<n>|default]|radius|gain <emitter|all> [<v>|default] | "
              "animprop status|list|pose <k|rest|clock>|reset|pick <tick|frame|default>|trace [<idx> <frames>]|"
              "selftest [plant]|plant [off|unheld] | "
              "cropfield status|list|near [<n>]|cut <idx> <tile|all>|reset|stub <sway|still|none>|drops <n>|height <n>|blocks <on|off> | "
              "lights [status]|sunfirst [on|off|default]|pool [<n>|default]|shadow|shadowsmooth|shadowrate|"
              "shadowpulse|shadowinterp | "
              "graph [status]|reset|cap <opa|xlu|overlay> [<words>|default]|failsafe [on|off] | "
              "menu open|close|page <n>|primary [custom|vanilla]|sweep [l|r]|level [down|up]|filler [n]|"
              "stress [<n> [same]|off|memo <on|off>]|cursor [left|right|up|down|select|<id>]|probe [on|off]|"
              "kaleido|equips|hud|flight ...|song|inv <kind> <a> <b>|namepanel ...|dump | "
              "music [status|where|zones|scenes|bags|firstvisit|players|on|off|dwell <s>|fadeout <s>|fadein <s>|"
              "baseline|tracks|testplay <track> <placeholder> [fade_in_s]|teststop [s]|combat ...] | "
            "keepinput [on|off] | kaleidoinput [on|off] | altassets [on|off] | staticbake [status|on|off|rebake|reset|link <a> <b>|sort on|off|props|"
              "scroll [list|clear|<path> <du> <dv>]|clock [<s>|run]|texclear|"
              "wind [list|reset|saved|<key> <value>...]|xlu [on|off]|rigid [on|off]|shade [on|off]] | "
              "colview [status|climb on|off] | "
              "imgui status|dump [kind]|click [kind:]<label>|clickat <x> <y>|key <name> | "
            "mipmaps [status|archive|on|off|lod <mode>|bias <n>] | save <fileNum> | loadsave <fileNum> | mark <text>";
    }
    return 1;
}

// The dev console's hint tree for `agenttest` (sturdy-bassoon#292). A subcommand that forwards to another
// console command's parser (`agenttest boat ...` runs RsBoatConsole_Run, the `boat` command's own) borrows
// that command's tree with `=<command>`; the rest are agenttest's own and are written out here.
const ConsoleSink::Hints agentTestHints("agenttest", R"(
perf <ticks>             game ticks between fps markers
state                    where Link is, as a marker
goto <x> <y> <z> [yaw]   teleport Link to a point
walk <frames> [sx] [sy] [btn] [at]   hold the left stick for N frames
walkyaw <frames> <yaw> [mag]   walk toward a world heading
look <frames> [rx] [ry]  hold the right stick (free look)
press <buttons> [frames]  tap buttons, default 2 frames
hold                     keep buttons held between other inputs
  none                   let everything go
  <buttons>              comma list, e.g. Z or A,R
ocarina <notes> [hold] [gap]   play notes: A,CDOWN,CRIGHT,CLEFT,CUP
song                     play a named ocarina song
  zelda                  Zelda's Lullaby
  epona                  Epona's Song
  saria                  Saria's Song
  sun                    Sun's Song
  time                   Song of Time
  storms                 Song of Storms
  minuet                 Minuet of Forest
  bolero                 Bolero of Fire
  serenade               Serenade of Water
  requiem                Requiem of Spirit
  nocturne               Nocturne of Shadow
  prelude                Prelude of Light
stats                    roll and sword swing counts
rooms                    the scene's room transition actors
time                     set the time of day
  dawn                   early morning
  day                    midday
  dusk                   evening
  night                  midnight
  <value>                clock 0..65535, 0x hex ok
eventflag                read or set a save event flag
  <flag>                 the flag number, 0x hex ok
    on                   set it
    off                  clear it
sunssong                 start Sun's Song's effect without playing it
display                  window size against render size
env                      the outdoor lighting inputs and output
  lights                 every light setting the scene holds
camclear                 does the camera's near plane poke through walls
ray                      line test between two points: kind, from, to
  projectile <x y z> <x y z>   what arrows, seeds and nuts fly on
  entity <x y z> <x y z>       what Link's own probes use
  hookshot <x y z> <x y z>     the hookshot's test, boat walls pass
  boomerang <x y z> <x y z>    same test as the hookshot
  camera <x y z> <x y z>       what the camera's line tests use
  any <x y z> <x y z>          skips nothing
trace <ticks>            pre and post markers each tick, 0 cancels
octrace <ticks>          one ocarina marker each tick, 0 cancels
ocstall                  stall the game during ocarina playback
  off                    cancel the stall
  <ms>                   how long to stall, in milliseconds
    <tick>               playback tick to stall at
cutscene                 make the next scene load a cutscene entry
  off                    next load enters plain
  <layer>                0..15, or an index 0xFFF0..0xFFFF
fog =fog                 the fog command's options
tiers                    update far actors less often
  off                    back to vanilla updating
  <near> <mid> <n> [mitb] [drawcull]   radii, then every nth tick
roomdist                 pick the room by nearest centre
  off                    back to vanilla room switching
  [hysteresis]           extra distance before a room change
uncull                   stop camera culling of every live actor
kill <actor>             remove every live copy of an actor, name or id
framedetail              the perf line's frame-account timers
  on                     time the frame's parts (the default)
  off                    stop timing them, to measure their cost
lateread                 the late depth readback, for this session
  on                     flare and glows read depth a tick late (the default)
  off                    wait for the GPU's answer each tick
  status                 report which is in force
  trace <ticks>          sun depth, flare and glows each tick, 0 stops
tickup                   the six idle per-tick savings, for this session
  on                     all six (the default)
  off                    look up, sweep and clean up every tick
  status                 the switches, and what each has done so far
  memo <0|1>             remember Link's display-list lookups
  cosm <0|1>             skip the cosmetics sweep with no rainbow on
  hooks <0|1>            skip the hook cleanup with nothing queued
  dlist <0|1>            remember every other display list drawn by name
  npc <0|1>              hold what each RS NPC's archive has
  model <0|1>            hold a quest-giver's pointer to its model
  verify <0|1>           check every remembered lookup against a fresh one
settle                   actors standing still skip their floor check, this session
  status                 the mode, the last tick's counts, what woke actors
  off                    every one checks every tick, but the far ones: standdown off too
  on [refresh]           skip it (the default), with a check every [refresh] ticks
  verify [refresh]       check anyway, and count what a skip would have missed
standdown                far RS actors leave the collider list and stand down, this session
  status                 the distances, the last tick's counts, what woke actors
  off                    every actor updates and registers wherever Link is
  on [collider] [update] [band]   units from Link, all three or none (1000 1200 100)
firec                    how matrices are recorded for in-between frames, this session
  status                 the mode, the last tick's size, how it paired
  off                    a tree of maps, built anew every tick: the control
  on                     flat arrays, reused (the default)
  verify                 both, and count in-between frames that differ
benchspawn <actor> <n> [params] [dist] [cols] [spacing] [rotx]   a grid of n actors behind Link
benchcheck <actor>       how many stand, on what, and a hash of where
benchnudge <actor> <dx> <dy> <dz> [vy]   move every copy, thrown upward by vy
sceneflag <scene> [value]   read or set a scene's chest and switch flags
worldflag                read or set a project world flag
  count                  how many flags are set
  <n>                    read flag n
    0                    clear it
    1                    set it
queststore               the raw quest store, no definitions needed
  count                  how many entries are touched
  <id>                   read a quest's status and step mask
    <status> <mask>      write both, mask accepts 0x hex
questpred                evaluate one predicate, negate 0 or 1
  0 <a> <b> <negate>     always true
  1 <a> <b> <negate>     quest a has status b
  2 <a> <b> <negate>     quest a has step b set
  3 <a> <b> <negate>     world flag a is set
  4 <a> <b> <negate>     all of quest a's steps are set
  5 <a> <b> <negate>     quest a's prerequisites are met
quest =quest             the quest command's options
npc =npc                 the npc command's options
region =region          the region command's options
rstext =rstext          the text files' command
gear =gear              the gear command's options
wield =wield            the wield command's options
worldctx =worldctx       the worldctx command's options
worldmap =worldmap       the world map image: size, storey, Link's pixel
rssprite =rssprite       draw packed RS sprites on screen by token
minimap =minimap         the round HUD minimap: mode, radius, what it drew
dungeonmap =dungeonmap   the dungeon map: the area, its style, what it drew
swim =swim               the swim command's options
stairs =stairs           the stairs command's options
warps =warps             the warps command's options
interaction =interaction  the interaction command's options
boat =boat               the boat command's options
balloon =balloon         the balloon command's options
rsnpc =rsnpc             the rsnpc command's options
items =items             the items command's options
trial =trial             the trial command's options
rsfire =rsfire           the rsfire command's options
rsambience =rsambience   the rsambience command's options
animprop =animprop       the animprop command's options
cropfield =cropfield     the cropfield command's options
lights =lights           the lights command's options
graph =graph             the graph command's options
menu =menu               the menu command's options
music =rsmusic           the rsmusic command's options
staticbake =staticbake   the staticbake command's options
colview =colview         the colview command's options
imgui =imgui             the imgui command's options
mipmaps =mipmaps         the mipmaps command's options
keepinput                keep injected input across the next scene load
  on                     arm it
  off                    disarm it
kaleidoinput             let injected input run while paused
  on                     allow it
  off                    stand down
altassets                alternate assets, as the menu checkbox
  on                     use them
  off                    use the originals
save <fileNum>           write the save to slot 0..2
loadsave <fileNum>       read a save slot back into the game
mark <text...>           put a note in the marker log
)");

// ShipInit functions run again whenever a config or preset is loaded, so COND_HOOK (which unregisters
// its previous hook first) keeps every hook registered exactly once.
void RegisterAgentTest() {
    COND_HOOK(OnGameFrameUpdate, true, OnGameFrameUpdateAgentTest);
    COND_HOOK(OnZTitleUpdate, true, OnZTitleUpdateAgentTest);
    COND_HOOK(OnSceneInit, true, OnSceneInitAgentTest);
    COND_HOOK(OnPlayerUpdate, true, OnPlayerUpdateAgentTest);
    COND_HOOK(OnGameStateMainStart, true, OnGameStateMainStartAgentTest);
    COND_HOOK(OnOcarinaNote, true, OnOcarinaNoteAgentTest);

    auto console = Ship::Context::GetRawInstance()->GetConsole();
    if (!console->HasCommand("agenttest")) {
        console->AddCommand(
            "agenttest",
            { AgentTestCommand,
              "Agent test loop: perf <ticks> | state | goto <x> <y> <z> [yaw] | "
              "walk <frames> [stick_x] [stick_y] [buttons] [at_frame] | walkyaw <frames> <yaw> [mag] | "
              "look <frames> [rx] [ry] | "
              "press <BUTTONS> [frames] | hold [<BUTTONS>|none] | ocarina <NOTES> [hold] [gap] | song <name> | stats | "
              "rooms | time <dawn|day|dusk|night|value> | eventflag <flag> [on|off] | sunssong | display | "
              "trace <ticks> | octrace <ticks> | ocstall <ms> <tick>|off | "
              "cutscene <index>|off | fog <near> <far> [r g b] [max=<m>]|world <start> <end> [r g b] [clip=<c>]|haze <H> <F>|status|off | tiers <near> <mid> <n> [mitb] [drawcull]|off | "
              "roomdist [hysteresis]|off | uncull | kill <actor> | framedetail [on|off] | lateread [on|off|status|trace <ticks>] | tickup [on|off|status]|[memo|cosm|hooks|dlist|npc|model|verify <0|1>]... | settle [status]|off|on [refresh]|verify [refresh] | standdown [status]|off|on [<collider> <update> <band>] | firec [status]|off|on|verify | "
              "benchspawn <actor> <n> [params] [dist] [cols] [spacing] [rotx] | benchcheck <actor> | benchnudge <actor> <dx> <dy> <dz> [vy] | sceneflag <sceneId> [value] | "
              "worldflag count|<n> [0|1] | "
              "queststore count|<id> [status mask] | questpred <kind> <a> <b> <negate> | "
              "quest list|dump <id>|start <id>|setstep <id> <n>|clearstep <id> <n>|check <id> <n>|complete <id>|"
              "journal <id|all> [runs]|parse <text...>|badcheck|overlay [on|off|all|<id>]|"
              "force <id>|reset <id>|debugwipe | "
              "npc list|dump <id>|resolve <id>|actors|badcheck | "
              "region get|set <uk|us>|toggle|expand <text...>|overlay [on|off] | "
              "rstext status|list [prefix]|get <key>|reload | "
              "gear [list]|give <token>|take <token>|equip <token> [b|cleft|cdown|cright]|unequip <token>|arrows [<count>|capacity <n>|tier <n>|drop <count>|roll <drop> <times>]|"
              "icon [reload [token]|watch on|off] | "
              "wield [status]|roll carried|aimed|drawn|string <degrees>|roll list|stretch <percent>|bend <degrees>|slim <percent>|lean <degrees>|left <units>|arrow <units> | "
              "worldctx get|set <unset|solo|0xNN>|pick <map>|scenes <map> | "
              "worldmap [status]|storey ground|all|current|below|debug off|whole|link|block <w> <h>|pixel <x> <z> | "
              "rssprite [status]|info <token>|show <token> <x> <y> [<w> [<h>]]|layout|filter bilerp|point|"
              "blend xlu|cutout|panel on|off|clear | "
              "minimap [status]|icons|mode north|rotate|radius <tiles>|default|filter bilerp|point|snap on|off|"
              "walls image|lines|wallwidth <n>|default|diagwidth <n>|default|diagstrength <percent>|default|"
              "walledge crisp|soft | "
              "swim status|on|off|length <s>|default|budget <ticks>|drown|refuge here|clear|points | "
              "stairs list|dump <id>|menu <id> <row>|where|go <id> <row>|status|fade [ticks|default]|"
              "bump [on|off|default|hold <ticks|default>]|actors|badcheck | "
              "warps list|dump|where|status|badcheck | "
              "interaction status|list|describe <id>|badcheck|spawn <id> <n> [dist] [cols] [spacing]|clear | "
              "boat list|spawn [<x> <z> [<yaw>]]|probe <x> <z>|water <x0> <z0> <x1> <z1> <y>|water clear|board [<idx>]|helm on|off [<idx>]|drive <t> <turn> <ticks>|"
              "lakehylia [on|off]|lakelevel [full|drained]|cam [..]|hud [on|off]|cull [on|off]|clear | "
              "rsnpc status|blend [on|off|default]|fade [<s>|default]|play <idx|all> <name>|palette [on|off]|"
              "mtx [on|off|verify|room <slots>|room default] | "
              "balloon list|spawn [<x> <z> [<yaw> [<height>]]]|board [<idx>]|controls on|off [<idx>]|"
              "drive <t> <turn> <lift> <ticks>|tune [..]|cam [..]|abandon [..]|field [on|off]|clear | "
              "items list|give <item> [n]|take <item> [n]|set <item> <n>|reset|float <item> [n]|"
              "spawn <item> [n] [once <flag>]|hud [on|off]|groundcount [on|off] | "
              "trial status|start <swordfish|shark|marlin>|reset|crates|goto <0-35> | "
              "rsfire list|pool|distance [<n>|default]|glow [on|off|default] | "
              "rsambience [status]|on|off|max [<n>|default]|radius|gain <emitter|all> [<v>|default] | "
              "animprop status|list|pose <k|rest|clock>|reset|pick <tick|frame|default>|trace [<idx> <frames>]|"
              "selftest [plant]|plant [off|unheld] | "
              "cropfield status|list|near [<n>]|cut <idx> <tile|all>|reset|stub <sway|still|none>|drops <n>|height <n>|blocks <on|off> | "
              "lights [status]|sunfirst [on|off|default]|pool [<n>|default]|shadow|shadowsmooth|shadowrate|"
              "shadowpulse|shadowinterp | "
              "graph [status]|reset|cap <opa|xlu|overlay> [<words>|default]|failsafe [on|off] | "
              "menu open|close|page <n>|primary [custom|vanilla]|sweep [l|r]|level [down|up]|filler [n]|"
              "stress [<n> [same]|off|memo <on|off>]|cursor [left|right|up|down|select|<id>]|probe [on|off]|"
              "kaleido|equips|hud|flight ...|song|inv <kind> <a> <b>|namepanel ...|dump | "
              "music [status|where|zones|scenes|bags|firstvisit|players|on|off|dwell <s>|fadeout <s>|"
              "fadein <s>|baseline|tracks|testplay <track> <placeholder> [fade_in_s]|teststop [s]|combat ...] | "
              "keepinput [on|off] | kaleidoinput [on|off] | altassets [on|off] | staticbake [status|on|off|rebake|reset|link <a> <b>|sort on|off|props|"
              "scroll [list|clear|<path> <du> <dv>]|clock [<s>|run]|texclear|"
              "wind [list|reset|saved|<key> <value>...]|xlu [on|off]|rigid [on|off]|shade [on|off]] | "
              "colview [status|climb on|off] | "
              "imgui status|dump [kind]|click [kind:]<label>|clickat <x> <y>|key <name> | "
              "mipmaps [status|archive|on|off|lod <mode>|bias <n>] | save <fileNum> | loadsave <fileNum> | mark <text>. "
              "walk/press inject controller 1 for N frames and end with an input_done marker.",
              { { "subcommand", Ship::ArgumentType::TEXT }, { "value", Ship::ArgumentType::TEXT, true } } });
    }
}

} // namespace

static RegisterShipInitFunc initFunc(RegisterAgentTest);

// AgentTest.h, sturdy-bassoon#253: one clock read a frame attempt, for the perf marker's frame_* and tickf_/restf_
// fields. Agent mode only: nothing else reads them.
extern "C" void AgentTest_NoteFrameEnd(int rendered, int firstOfTick) {
    if (!sAgentMode) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (sFrameHave) {
        const double ms = std::chrono::duration<double, std::milli>(now - sFrameLast).count();
        const uint32_t cap = OTRGlobals::Instance->GetInterpolationFPS();
        sFrameMaxMs = std::max(sFrameMaxMs, ms);
        sFrameLate += (cap > 0 && ms > 1.2 * 1000.0 / cap) ? 1 : 0;
        sFrameGaps++;
    }
    sFrameLast = now;
    sFrameHave = true;

    // tickf/restf. A dropped attempt neither ends a gap nor uses up the tick, so the next rendered frame's gap
    // spans it and that frame is still the tick's.
    if (firstOfTick) {
        sTickPending = true;
    }
    if (!rendered) {
        sFrameDrops++;
        return;
    }
    if (sRenderedHave) {
        const double ms = std::chrono::duration<double, std::milli>(now - sRenderedLast).count();
        (sTickPending ? sTickf : sRestf).Add(ms);
    }
    sTickPending = false;
    sRenderedLast = now;
    sRenderedHave = true;
}

// The marker channel, opened up to gameplay code (sturdy-bassoon#58 P3). This is what lets an actor
// make an in-game conversation ASSERTABLE - a screenshot shows a textbox, a marker names the rule
// that produced it. Outside agent mode the line still goes to the engine log, and only there
// (sturdy-bassoon#97): an ordinary session should not grow a marker file nobody reads, but the
// sessions where a human judges a conversation are exactly the ones worth a record. Every caller is
// an event, never a per-frame stream, which is what makes that affordable. A call made before the
// console-logo tick decides sAgentMode (from a ShipInit function, say) reads as "not agent mode" and
// reaches the engine log only - so ShipInit-time code still wants a pull-based report.
extern "C" void AgentTest_WriteMarker(const char* text) {
    if (text == nullptr) {
        return;
    }
    if (!sAgentMode) {
        LogEvent(text);
        return;
    }
    WriteMarker(text);
}

// Called by PadMgr_ProcessInputs for controller 1, once per frame (sturdy-bassoon#161); see InjectPad.
extern "C" void AgentTest_InjectPad(Input* input) {
    InjectPad(input);
}
