# `app` — Voxel executable (`voxel.exe`)

Blood executable that drives the `gpu` shim: window/device creation, world loading + meshing,
the render loop, and from M5 the **Quick mode** UI shell over the live world. `main` provides
`std.sys.SystemEnv`, `std.sys.SystemFs`, `std.sys.SystemStdio`, `std.sys.Clock.Live`,
`std.mem.Arena`, `std.tasks.PoolTasks`, and `gpu.Vx` and calls `run()`.

## Files

| File | Contents |
|---|---|
| `package.blood` | Deps: `gpu` (`allow_ffi`), `anvil`, `mcdata`, `mesh`, `scene`, `image` (logo decode; still encode PNG / JPG / WebP). Entry `app.main`. |
| `app.blood` | CLI flags, DXGI adapter list, window/device creation, world loading (`RegionState` + `load_region`: chunks → registry → bake → mesh → upload; reusable across streaming reloads, old GPU meshes destroyed before re-upload; two-phase `prepare_world` (validation: folder root, level.dat, jar read + pack build, tint lookup, regions) → `commit_world` (region load + editor state + load report) reused by the CLI/`last_world` start, home-screen picks and live world switching), home-screen and mesh-demo (`init_mesh_demo`) modes, the render loop (pending world load / mode switch drain → camera tick + region re-center check → shadow → sky/world → translucent → UI), still triggers (Render 4K / F9 / `--render`), title bar, load report (`lights: ...`, `water: ...`, `metal: ...`, concise `region: center chunk (cx, cz), ...` line on every load/reload), summary, exit codes. Also owns the emissive light collection: `collect_emissive_into` scans loaded sections with `mcdata.emissive_for` (block centers, 512 nearest the camera focus, reusable buffer), `select_lights_into` picks the nearest 64 to the camera each frame and uploads via `gpu.App.set_lights`; `--lights off` uploads none and zeroes god rays. |
| `camera.blood` | Pure camera model shared by the live loop and stills: `CameraMode` (Orbit / Fly / Iso, `next`, `label`, `hint`, `resolve_camera_arg`, `camera_chip_label`), Orbit/Iso pan + clamping (`orbit_pan`, `iso_pan`, `orbit_blocks_per_px`, `iso_blocks_per_px`, `clamp_pivot_y`), Fly look/move (`fly_forward`, `fly_right`, `fly_look`, `fly_look_at`, `fly_move_vector`, speed step, `fly_from_orbit`, `orbit_from_fly`), iso zoom, view-projections with explicit vertical FOV (`orbit_view_proj_fov`, `fly_view_proj_fov`, `iso_view_proj` ortho D3D 0..1 + aspect, `camera_view_proj_fov`, `camera_still_view_proj_fov`, `fov_rad_from_deg`; `FOV_MIN_DEG` 25 / `FOV_MAX_DEG` 80), `camera_shade_eye` / `camera_focus` / `camera_focus_dist`, Home focus cycle (`home_step`), time step (`time_step_hours`), region re-center (`recenter_threshold`, `recenter_chunk`), 256-bit held-key helpers (`key_set`, `key_is`, `keys_clear`) and the virtual-key constants (incl. `KEY_1`/`KEY_2` for Ctrl+1/Ctrl+2). |
| `clip.blood` | Diorama clip region model (M17, pure/tested): `ClipShape` constants (`CLIP_SHAPE_CYLINDER`/`CLIP_SHAPE_BOX`), `ClipRegion` (`enabled`, `shape`, `cx`, `cz`, `radius`, `half_w`, `half_d`, `bottom_y`, `top_y`), `ClipBounds`, `ClipArg`, `clip_active`, `clip_contains` (block cell = centre `+0.5`), `clip_chunk_maybe_intersects`, `clip_bounds`, `clip_from_pivot` (Y = `[floor(pivot.y)+bottom_off, floor(pivot.y)+top_off]`), `clip_region_make`, `clip_same`, `clip_to_mesh` (→ `mesh.MeshClip`), `clip_describe`/`clip_fmt`, `resolve_clip_shape_arg`, settings normalizers and CLI parsers (`parse_clip_arg`, `parse_clip_y_arg`, `parse_clip_center_arg`). Default framing: cylinder r=26, −14/+34. |
| `studio.blood` | Studio workspace shell + live overrides + panel widgets: `LookTweaks` (per-field `has_*` flags + absolute values, Exposure as a multiplier; `apply_tweaks`, `tweak_count`, `tweaks_any`), tab/section/control-id constants, `SIZE_PRESETS` (8: 1080p → 8K incl. 1024/2048/4096 squares + 2160×3840 vertical), `studio_build_rows` (fixed-size stack array of `StudioRow`s with screen rects + `vis` clip flag from the shared scroll offset — same list drives hit-testing and drawing; Look → Recipes grid `CID_B_RECIPE0..6`, World → Find a shot list `CID_B_SHOT0..4` + `CID_B_SHOT_NEXT`), `QuickState` Studio helpers (`set_studio`, `set_studio_tab`, `toggle_section`, `reset_tweaks`, `dof_on`, `focus_dist`, `effective_template`, `cycle_template`, `set_size_preset`, `size_preset_active`, `target_label`, `home_goto`, `reset_camera`, `reset_all_settings`, `to_settings`), slider specs/value mapping/clamping/reset (`studio_slider_*`, `slider_track_rect`), cycle/toggle/button logic (`studio_control_click` incl. recipes + shots, `studio_cycle_step` incl. prev/next aspect, `particle_kind_title`), slot-cached number formatting (`fmt_cached`, `studio_slider_text`, `studio_rig_text` — no per-frame string building), `StudioInfo`/`StudioStrings` read-only info strings, path/format helpers (`path_basename`, `brief_text`, `format_block_pos`, `round_dec`, `wrap_deg_180`), widgets (`panel_slider`, `panel_toggle`, `panel_cycle`, `panel_button`, `section_header`, `info_row`, `info_wide`, `studio_dot`), `draw_studio` + rail/row drawing, and interaction (`studio_on_mouse_down`, `studio_on_mouse_drag`, `studio_on_wheel`, `studio_scroll_clamped`, `studio_wheel_scroll`). |
| `settings.blood` | App-level `settings.json` (`%LOCALAPPDATA%\Voxel\settings.json`): `AppSettings` (`@derive(std.Json)`: `theme` system/dark/light, `studio_on`, `look`, `filter`, `fx_layer`, `aspect`, `template` ("" = follow aspect), `still_w`/`still_h` (0 = default), `out_dir` override, `samples` 1..32, `format` png/jpg/webp, `quality` 1..100, `transparent`, `renderer`/`pt_samples`/`pt_bounces`/`pt_denoise`, clip fields, style fields, `last_world` (most recent world root, "" = none), `recent_worlds` (Vec<str>, most recent first, deduped case-insensitively, max 8)), `normalize_settings`, `normalize_appearance`, `resolve_theme_name(appearance, system_light)` (System follows Windows `AppsUseLightTheme`: 1 → light, 0/-1 → dark; explicit dark/light override), `appearance_summary(appearance, system_light)` ("Light (System)" / "Dark (System)" / "Light" / "Dark"), pure recent-worlds helpers (`path_trim_trailing`, `path_eq_ci`, `recent_worlds_add`, `normalize_recent_worlds`, `recent_leaf_name`, `RECENT_WORLDS_MAX` = 8), startup precedence (`StartContext`, `choose_start_mode`, `START_HOME`/`START_WORLD`/`START_DEMO_MESH`/`START_DEMO_GRADIENT`), `encode_app_settings`, `decode_app_settings` (corrupt / wrong-typed JSON → defaults), `app_data_dir`, `settings_file_path`, `load_app_settings`, `save_app_settings`. |
| `fx.blood` | 3D FX emitter layers (M25, pure/tested): `FxKind` (Sparks / Orbs), 7 `FxPreset`s (`FX_PRESETS`: Ember burst, Campfire sparks, Magic sparkle, Welding spray, Fireflies, Floating orbs, Fairy dust; `fx_preset_at`, `fx_preset_index_of` ids/names/aliases, `fx_preset_cycle_id` within kind), 8-entry colour table (`FX_COLOR_NAMES`/`FX_COLOR_RGB`, `fx_color_title`/`fx_color_rgb`/`fx_color_index_of`), `FxEmitterInst` + range clamps (`fx_clamp_inst`, `fx_clamp_pos`), GPU mapping (`fx_to_gpu`, `fx_fill_gpu` 16-slot stack array with the 4096-particle budget), placement (`fx_focus_pos`, `fx_pick_position`, `fx_arm_place`, `apply_fx_pick`), list editing + cached labels (`fx_add`, `fx_add_at_focus`, `fx_store`, `fx_delete`, `fx_select`, `fx_clear`, `fx_cycle_preset`, `fx_cycle_color`, `fx_refresh`, `fx_active`), Studio slider bridge (`fx_slider_value`/`_set`/`_reset`), CLI parser `parse_fx_emitter_arg` (`--fx-emitter`), settings records (`FxEmitterSave`, `fx_save_from_inst`, `fx_inst_from_save`, `fx_normalize_saves`, `fx_saves_from_q`, `fx_load_saves`, `fx_set_list`). |
| `overlay.blood` | Branding + display-effects helpers (M26, pure/tested): overlay-image blend modes (`OVERLAY_BLEND_NORMAL/SCREEN/ADD/MULTIPLY/OVERLAY/SOFTLIGHT`, `overlay_blend_count/id/title`, `resolve_overlay_blend_arg`, `next/prev_overlay_blend`), fit modes (`OVERLAY_FIT_CONTAIN/COVER/STRETCH`, `overlay_fit_id/title`, `resolve_overlay_fit_arg`, `next/prev`), clamps (`clamp_logo_scale` 0.5..2.0, `clamp_logo_opacity` 0.1..1.0, `clamp_credits_scale` 0.6..1.6, `clamp_credits_opacity` 0.3..1.0, `clamp_overlay_opacity` 0..1, `clamp_lens_dirt` 0..1.2), `OverlayImage` + `empty_overlay_image` + `load_overlay_image` (pkg/image decode + Lanczos downscale to OVERLAY_MAX_EDGE 2048), `OverlayImageArg` + `parse_overlay_image_arg` (`--overlay-image PATH[,OPACITY[,BLEND[,FIT]]]`), `IMAGE_FILE_FILTER`, and single-line text editing (`KEY_BACKSPACE` 8 / `KEY_RETURN` 13, `TEXT_FIELD_NONE/CREDITS/MARK`, `TEXT_FIELD_MAX_BYTES` 96, `text_cp_len`, `text_append_cp` UTF-8 encode, `text_drop_last_cp` backspace, `text_ends_with_cp`, `utf8_decode_first`, `utf8_truncate`). | 
| `home.blood` | Home / empty-state screen (M22): `HomeState` (hover + inline error line, `set_error`/`clear_error` cache a pre-shortened display string), `HomeAction` (None / OpenFolder / OpenDemo / OpenRecent), `HomeLayout` + `home_layout(w, h, has_error, recent_n)` (centered 560 px card: mark/title/subtitle/hint, Open folder… + Try the demo scene buttons, error line, up to 5 recent rows, assets/version footer), `home_on_event` (hover, left clicks on the buttons / recent rows, Enter = open folder), `draw_home` (scrim + themed card drawn with the UI batch), and the QuickState recent-world helpers `set_recents` / `record_recent` / `remove_recent` (cached `recent_worlds` / `recent_labels` / `recent_short`, `last_world`, `settings_rev`). |
| `materials.blood` | Material overrides (M15): `MaterialRule` (selector, `ScopeKind` World/Single/Box/Connected + positions, `MaterialClass` Auto/Water/Glass/Ice/Emissive/Metal/Foliage/Snow/Stone, texture layer, tint multiplier, emissive light colour/power/intensity/radius), `normalize_material_rule` / `normalize_material_rules`, `materials.json` codec (`encode_material_rules`, `decode_material_rules`, `material_file_path`, `load_material_rules`, `save_material_rules` — corrupt/missing → `[]`), `rule_matches_name` / `rule_scope_contains` / `rule_matches_block` (ordered rules, later wins per aspect), `extra_material_textures`, `compile_material_overrides` (`mesh.MatOverrides` bound to the table), `flood_connected` / `flood_connected_info` / `resolve_connected_rule` / `resolve_material_rules` (6-neighbour same-state fill, cap 100k, sorted positions), `material_light_for` / `rule_light_scan_flags` (light intensity/radius/colour, class Emissive on non-emissive blocks, Water/Glass/Ice/Snow/Stone switch emitters off), `rule_kind_touched` / `material_kind_for` (water/metal scan class overrides), `scan_state_counts` (block-name inventory sorted by count, preformatted labels), `raycast_blocks` (voxel DDA) + `apply_material_pick`, `parse_material_rule_arg` (`--mat` syntax), Studio editor state helpers on `QuickState` (`set_material_context`, `mat_select_state`, `mat_select_rule`, `mat_ensure_rule`, `mat_cycle_class`/`_texture`/`_color`, `mat_toggle_emissive`, `mat_choose_scope_world`, `mat_arm_pick`, `mat_slider_value`/`_set`/`_reset`, `mat_toggle_rule`, `mat_delete_rule`, `mat_clear_rules`, `refresh_material_view`, `mat_rule_summary`, `mat_pick_hint`). See "Material overrides (M15)". |
| `theme.blood` | Design tokens from `docs/ui-drafts.md` ("Colors — dark and light themes"): `Theme.dark()` / `Theme.light()` / `theme_for(name)`, RGBA8 packing helpers (`rgba`, `rgb`, `with_alpha`), `clamp01`, `lerpf`. |
| `ui.blood` | 2D primitives over `gpu.UiBatch` (rects, rounded rects via CPU triangle fans, circles, panels, outlines, text helpers) and the Voxel widgets: `chip`, `primary_button`, `plain_text_toggle`, `slider`, plus `Rect` + `hit(rect, x, y)`. |
| `filters.blood` | Camera-filter table (10 film-style filters: `FilterSpec`, `filters()`, `filter_at`, static allocation-free `filter_label`/`filter_name`/`filter_id_at`, `next_filter`/`prev_filter`, `filter_index_of`, `resolve_filter_arg`) and the pure `apply_filter(rig, spec)` merge over a `LightRig` (multiplicative bloom/sat/contrast/exposure/tint/gamma, additive lift/vignette/warmth/halation/grain, mono max; FX fields pass through). |
| `style.blood` | Stylised effect cards (M19, pure/tested): `style_kind_count` 9, `next_style_kind`/`prev_style_kind`, `style_kind_id`/`style_kind_title`/`style_kind_short` (None, Cel / Toon, Pixelate, Posterize, Halftone, Dither, CRT, RGB Split, Sketch), `resolve_style_kind` (ids + aliases), `style_default_amount` 0.8, `style_default_param` (pixelate 0.20, halftone 0.35, rgb_split 0.30, else 0.5), shader-mirroring param mapping helpers (`style_cel_bands`, `style_cel_edge_thr`, `style_pixelate_px`, `style_posterize_levels`, `style_halftone_cell`, `style_dither_levels`, `style_crt_curvature`, `style_rgb_split_px`, `style_sketch_cell`), `style_param_hint`/`style_param_detail` (Studio hint rows), outline colour cycle (`style_outline_count` 4, `style_outline_title`, `style_outline_rgb` display sRGB, `style_has_outline` only Cel/Sketch, `next`/`prev_style_outline`), `style_summary`, CLI `StyleArg` + `parse_style_arg` (`--style KIND[,AMOUNT[,PARAM]]`) and `parse_style_color_arg` (`--style-color R,G,B`, 0..1 floats or 0..255 bytes). M23 additions: custom `.vxshader` helpers (`ParamSpec`, `VxHeader`, `parse_vxshader_header`, `vxshader_prelude`/`wrap_vxshader_source`, `CustomCard`, `custom_card_new`, `custom_card_finish_labels`, `resolve_custom_card`, `custom_card_names_summary`, `scan_dir_ext`, `vx_version_cmp`/`pick_newest_dxc_version`, `find_dxc`, `vx_safe_tag`/`vx_first_line`/`vx_strip_temp_path`, `compile_vxshader`, `HlslStyleArg` + `style_is_hlsl_spec`/`parse_style_arg_hlsl`, `clamp_vx_param`), `.cube` LUT (`CubeLut`, `parse_cube_lut`, `cube_lut_to_rgba8`, `resolve_lut_file`, `lut_cycle_title`), split-tone preset tables (`split_shadow_*`, `split_highlight_*`, `resolve_split_shadow_arg`/`resolve_split_highlight_arg`, `split_balance_default`, `split_strength_default`). |
| `quick_mode.blood` | Quick mode state, layout, interaction and drawing, plus the shared QuickState used by Studio: light rigs (`time_rig`, `look_rig` with 22 preset rigs: `LOOK_IDS`/`LOOK_TITLES`/`LOOK_COUNT` 22, `LOOK_FEATURED_COUNT` 12, `look_cycle`, static `look_id_at`, `look_title`, `look_index_of`, `look_category`, `look_default_filter`, `next_look_id`, `time_in_rig`, `rig_to_params` incl. `emissive_gain`, `leaf_translucency`, `godray_intensity`, `godray_decay`, `micro_pbr`, water mood fields, cloud slab `cloud_altitude`/`cloud_thickness`/`cloud_cover`/`cloud_speed`, particle `particle_kind`/`particle_amount`/`particle_size`/`particle_speed`/`particle_bokeh` and finishing FX `lens_flare`/`leak`/`leak_phase`/`star_filter` fields), world-mood suggestion (`MoodStats`, `suggest_look`, `mood_why`, `mood_suggest_line`, `SuggestionGate`, `QuickState.offer_suggestion`/`apply_suggested_look`, cached `suggestion_txt`, suggested canvas chip + click), preset/filter/FX cycles, `FrameAspect` (6 presets: `Wide16x9`, `Square1x1`, `Portrait4x5`, `Landscape3x2`, `Tall9x16`, `Cinema239`; `next`/`prev`/`toggled`/`label`/`ratio`, `resolve_aspect_arg`, `aspect_is_full`, `frame_rect` center crop/pad guide), recipes (`RECIPE_LABELS`, `RECIPE_IDS`, `RecipeSpec`, `recipe_spec`, `resolve_recipe_arg`, `recipe_active`, `QuickState.apply_recipe`/`next_recipe_apply`), Find-a-shot state (`QuickState.set_shots`/`apply_shot`/`next_shot`, cached `shot_chip_txt`, `refresh_shot_chip`, fixed 5-slot candidate arrays), FX-layer helpers (`fx_layer_count`, `fx_layer_label`, `next_fx_layer`, `fx_layer_has_flare`/`_leak`/`_star`, `resolve_fx_arg`, `apply_fx` with the chip floors flare ≥0.75 / leak ≥0.6 / star ≥0.7), orbit camera helpers (`orbit_eye`, `orbit_drag`, `zoom_distance`), `QuickState` (looks/time/filter/fx_layer/aspect, recipe_idx/recipe_applied, shot candidates, camera mode + pivot + fly pose + `iso_size`/`fly_speed`, held keys, Home targets, `ui_hidden`, `render_requested` + toast, `current_rig` = base rig + Light time + Studio `LookTweaks` + filter + FX layer; Studio tab/scroll/collapse/drag/press state, appearance, `tweaks`, `fov_deg`, still size/template/out_dir overrides, `last_saved_path`/`last_saved_name`, settings revision, reload request, 64-slot format cache), `QuickState.set_camera_mode`/`cycle_camera`/`cycle_fx`/`home_jump`/`step_time`/`set_studio`/`request_render`/`toggle_aspect`, `QuickLayout.compute` (also returns `studio`/`rail`/`panel`/`panel_view`; top bar unchanged; camera chip moves right of the panel in Studio), `QuickState.on_event` (mouse, Studio panel routing, wheel-over-panel scroll, Ctrl+1/Ctrl+2 Quick/Studio, Tab/C, Ctrl+Shift+F next shot, Home, `[`/`]`, H), `QuickState.tick`, `draw_frame_guide` (all non-16:9 aspects)/`draw_topbar`/`draw_canvas_chips`/`draw_statusbar` (shared with `draw_studio`), `draw_quick`. |
| `shotlist.blood` | Named shots list (M27, pure/tested + `std.sys.Fs`/`Env` persistence): `NamedShot` (complete state snapshot: name, world/region + `world_pivot`, camera mode/pivot/base/azimuth/elevation/distance/Fly pose/speed/Iso size/FOV, camera path keys/duration/easing/preview/playhead, look/time/tweaks/filter/FX layer, effect card kind/params/outline/rgb + custom card name, LUT path/strength, split toning + sharpen/clarity, branding text/logo path/scales/opacities, overlay image path/opacity/blend/fit/on, lens dirt, aspect/template/still size/format/quality/transparent/samples/renderer/PT settings, clip region, `fx_emitters`), `ShotKey`, `NamedShotFile` (`version` 1), `normalize_shot_name` (trim, 48-byte UTF-8 cap), `shotlist_find` (case-insensitive), `shotlist_upsert` (replace in place / append, cap 64), `shotlist_remove`, `normalize_named_shot`/`normalize_named_shots` (unknown enum strings fall back, numeric clamps, duplicate-name collapse), `encode_named_shots`/`decode_named_shots` (corrupt -> empty), `shots_file_path` (`VOXEL_SHOTS_PATH` -> `%LOCALAPPDATA%\Voxel\shots.json`), `load_named_shots`/`save_named_shots`, `shot_from_state`, `shot_apply_scalars` (pure, resolves custom card by stem/name), `shot_apply_assets` (logo/overlay reload + LUT selection), `shot_apply`, `shot_to_settings` (startup settings layer for `--use-shot`), `shot_summary`, `shot_names_joined`, `shot_file_slug`/`shot_file_name`/`shot_output_path` (`<dir>/<safe-name>.<ext>`), Studio helpers `shot_refresh_cache`, `shot_ui_save`/`shot_ui_update`/`shot_ui_delete`/`shot_ui_select`. See "Named shots list (M27)". |
| `shots.blood` | Find-a-shot auto scout: `block_path`, `block_is_interesting` / `shot_block_weight` (0 natural/uninteresting, 1 interesting build block, 2 glassy/emissive bonus; concrete/glass/quartz/bricks/wood building blocks/lanterns/copper/prismarine/wool/terracotta/purpur/… vs natural terrain), `pretty_block_name`, `ShotCandidate` (`center`, `count`, `dominant`, `label`, chunk), `ShotStat`, `shot_suppress_radius` (24-block base, `2*sqrt(count)` for hubs), `select_shot_indices` (score ranking + horizontal NMS), `shot_distance` (`24+sqrt(count)` clamped 26..55), `shot_eye`, `scan_shots_into` (per-chunk count/score/center/dominant top-list accumulation, top 16 ranked, candidates whose orbit eye cell or first 40 % of the sight line is blocked are skipped, up to 5 kept; reusable output buffer). |
| `still.blood` | Still composition/export: `StillTemplate` (clean / gallery / cinema, `next_template`, `template_name`, `template_title`), `still_template_for` (1:1 → Gallery, 2.39:1 → Cinema, others → Clean), `default_still_size` / `still_target_size` for all six aspects (16:9 3840×2160, 1:1 2048×2048, 4:5 2160×2700, 3:2 3240×2160, 9:16 2160×3840, 2.39:1 3840×1608) + `--size` parsing, pure `still_layout` (full-frame gallery card border inset 3 % per axis at any aspect, credits/logo inside the border, cinema 2.39:1 bars — no bars when the output is already ~2.39:1, letterbox for narrower aspects, pillarbox for wider; clean full-bleed; text scale from the 760 px live reference), `still_view_proj` (vertical-FOV-preserving reprojection for any W/H aspect; Fly/Iso stills use `camera_still_view_proj` with the active camera mode), output naming (`StillName`, `still_file_name_fmt`, `still_output_path_fmt`, `unique_output_path_fmt`, `batch_file_name` / `batch_output_path`, `sanitize_slug`, `path_dir`), formats (`StillFormat` Png/Jpg/Webp, `next_format` / `prev_format`, `format_name` / `format_ext` / `format_title`, `resolve_format_arg`, `format_for_path`), still option parsing/clamping (`parse_samples_arg` / `clamp_samples` 1..32, `parse_quality_arg` / `clamp_quality` 1..100 default 92, `batch_preview_size`), accumulation (`halton`, `sample_jitter` Halton(2,3) in [-0.5, 0.5) px, `jitter_view_proj` clip-space row0/row1 jitter, exact sRGB helpers `srgb_u8_to_linear` / `linear_to_srgb_u8` / `srgb_linear_lut`, `accumulate_sample` / `resolve_accumulated` linear-light averaging with coverage alpha), `LogoImage` + `load_logo` (pkg/image decode + Lanczos cap), `build_still_overlay` (overlay-only UI batches: guide/border/credits/mark + logo image quads, multi-copy soft shadow so credits read on white backdrops), `render_still_encoded` (single-sample direct GPU RGBA8 path, or N jittered `App.still_render` calls accumulated in linear light → PNG / JPG / WebP encode; transparent matte sets `BACKDROP_TRANSPARENT` and keeps alpha, JPG flattens over white). |
| `timeline.blood` | Camera paths & timeline + animation export (M18, pure/tested): `PathEase` (Linear / Smooth), `CameraKey` (`time_s`, `eye`, `target`, `fov_deg`), `CameraPose`, `CameraPath` (keys sorted by time, `duration_s` 2..120 s default 12, easing), `ease_param` (smoothstep), `catmull_rom`/`catmull_rom3`, `sample_path`/`sample_keys` (1 key constant, 2 keys eased lerp, 3+ keys uniform Catmull-Rom with clamped endpoints, fov lerp, time clamp), `path_view_proj`/`path_still_view_proj`, `capture_key` (Orbit/Fly/Iso), `QuickState` path helpers on the `path: CameraPath` field (`path_duration`, `path_time`, `path_camera_on`, `path_pose_if_active`, `effective_focus_dist`, `path_upsert_key`, `path_add_key_here`, `path_remove_last`, `path_clear`, `path_set_duration`, `path_scrub`, `path_play_toggle`, `path_preview_toggle`, `path_tick`, cached `path_chip_txt`/`path_keys_txt`), CLI parser `parse_path_keys_arg`, `scale_path_keys_to_duration`, animation plan (`anim_frame_count`, `anim_frame_time`, `anim_frame_base`/`anim_frame_name`/`anim_frame_path`, `anim_input_pattern`, `anim_output_paths`, `ffmpeg_encode_args`, `anim_fps_step`), `find_ffmpeg`/`run_process_argv`. |
| `app_tests.blood` | Pure-logic tests (tokens, hit testing, time→sun arc, time/preset rigs incl. HDR post/cloud/moon/star values, 22 preset rigs / backdrop / mist / DOF / tilt-shift / water / particle / FX expectations, world-mood suggestion thresholds + QuickState/Studio grid, 10-filter table + `apply_filter` merge + `--filter` parsing, `SceneParams` mapping, clock formatting, slider mapping, aspect + frame-guide geometry, orbit drag / zoom clamps, recipe/filter cycles, `QuickState` transitions incl. filter reset + custom time keeping rig defaults; still target sizes + `--size`/template parsing, gallery/clean/cinema layout geometry, output naming + paths, 1:1 vertical-FOV projection, render request + toast; M9: camera mode cycle/hints/`--camera` parsing, orbit/iso pan math + distance scaling + Y clamp, iso zoom and fly speed steps, Fly look/pitch clamp/move vector/boost/slow, orbit↔fly view-direction preservation, iso ortho projection finite/centered/aspect-aware + still view-proj per mode, Home spawn/player alternation, re-center threshold inside/outside + chunk guard, `[`/`]` time step wrap + Custom chip, held-key bitset helpers; finishing FX: rig `lens_flare`/`leak`/`leak_phase`/`star_filter` values per look, `rig_to_params`/`time_in_rig`/`apply_filter`/`apply_world_params` passthrough, FX layer labels/cycle/`--fx` parsing, chip floor merge + preset reset + still params, `+ Effect` / `FX: …` QuickState cycle). |

## Flags

```
voxel [--world <folder>] [--jar <path>] [--radius N] [--demo mesh|gradient]
      [--adapter N] [--w N] [--h N] [--frames N] [--tearing] [--help]
      [--theme dark|light] [--aspect 16:9|1:1|4:5|3:2|9:16|2.39:1] [--preset ID] [--filter ID]
      [--recipe ID] [--shot N] [--elev DEG]
      [--azimuth DEG] [--camera orbit|fly|iso] [--center X Z] [--center-chunk CX CZ]
      [--fly X Y Z] [--time H] [--lights on|off] [--fxaa on|off]
      [--particles on|off|snow|dust|embers] [--weather none|snow|dust|embers]
      [--fx off|flare|leak|star|all] [--style KIND[,AMOUNT[,PARAM]]] [--style-color R,G,B]
      [--style hlsl:<name>[,AMOUNT[,P0[,P1[,P2[,P3]]]]]] [--shader-dir DIR]
      [--lut PATH|off] [--lut-strength S] [--lut-dir DIR]
      [--split-shadow off|teal|blue|purple|warm] [--split-highlight off|warm|cream|cool]
      [--split-strength S] [--split-balance B] [--sharpen S] [--clarity S]
      [--suggest on|off] [--studio] [--home] [--no-settings]
      [--render <out.png>] [--size WxH] [--template clean|gallery|cinema]
      [--credits "TITLE | BY AUTHOR"] [--logo <path.png>] [--mark "text"] [--out <dir>]
      [--samples N] [--format png|jpg|webp] [--quality Q] [--transparent]
      [--renderer raster|pathtrace] [--pathtrace] [--pt-samples N] [--pt-bounces N]
      [--pt-denoise on|off]
      [--batch <outdir>] [--batch-recipes a,b,c] [--batch-size WxH] [--headless] [--clock S]
      [--clip cylinder,R|box,HW,HD] [--clip-y BOT,TOP] [--clip-center X,Z] [--no-clip]
      [--legacy-assets auto|on|off] [--mat RULE ...]
      [--path-keys "t|ex,ey,ez|tx,ty,tz[|fov];..."] [--path-ease linear|smooth]
      [--path-duration S] [--seconds S] [--anim DIR] [--anim-frames DIR]
      [--video OUT.mp4] [--fps N]
```

- **Startup precedence** (pure `choose_start_mode` in `settings.blood`, M22): explicit
  `--world DIR` → load it; else explicit `--demo mesh|gradient` → run the demo; else settings
  `last_world` when it is non-empty, still exists on disk and `--home` was not passed → reopen
  the last world; else the **home screen**. With no arguments the app therefore opens on home
  (not the old mesh demo); `--no-settings` never reads `last_world` → home unless `--world` /
  `--demo`. See "Home screen, world picker, recent worlds, live switching, System theme (M22)".
- `--world DIR` - render a Minecraft Java world around the player/spawn (the only mode with the
  Quick/Studio UI shell). `--jar`, `--radius` (0..8, default 4) as before.
- `--legacy-assets MODE` - legacy 1.8-1.12.2 jar asset synthesis (see "Legacy asset synthesis
  (M24)"): `auto` (default; synthesize when the pack has the legacy `textures/blocks` layout and
  no modern `textures/block`), `on` (force synthesis whenever legacy textures exist, even in a
  mixed pack) or `off` (disable; legacy blocks fall through to the magenta fallback and the
  missing-model list). Bad values exit 2.
- `--clip SPEC` — diorama clip region (world mode; see "Diorama clip region (M17)"): `cylinder,R`
  or `box,HW,HD` with extents 1..512 blocks (case-insensitive shape, e.g. `cylinder,26` or
  `box,28,22`). Only blocks inside the clip are emitted/scanned (hard cut edges, closed
  underside); centered on the orbit pivot (XZ) unless `--clip-center` is given, Y range from the
  pivot block Y + offsets. Precedence: **`--clip` > `--recipe` (diorama_card enables it) >
  settings.json > off**.
- `--clip-y BOT,TOP` — clip Y range as integer offsets from the pivot block Y
  (`[floor(pivot.y)+BOT, floor(pivot.y)+TOP]`), each −200..200 with `BOT <= TOP` (default
  −14,34; the diorama_card recipe uses −14,30). E.g. `--clip-y -16,40`.
- `--clip-center X,Z` — absolute world XZ clip center (continuous block coords, ±1e6; default:
  follow the orbit pivot). The Y base still comes from the pivot. Studio "Center on pivot"
  returns to pivot-following.
- `--no-clip` — force the clip off (overrides settings.json and `--recipe diorama_card`).
- `--path-keys "SPEC"` — camera path keyframes (world mode; see "Camera paths & timeline (M18)"):
  `t|ex,ey,ez|tx,ty,tz[|fov];...` — `t` seconds (0..3600), eye and look-at target in world blocks,
  optional vertical fov (default 45, 1..179); `;`-separated keys are sorted by time, duplicate
  times / bad numbers / > 32 keys exit 2 with a message. Sets the in-app path (duration defaults
  to the last key time, or 12 s if that is 0) without moving the interactive camera.
- `--path-ease linear|smooth` — per-segment easing for the path (default `smooth` = smoothstep
  ease-in-out; `linear` = constant speed along each segment).
- `--path-duration S` (alias `--seconds S`) — path duration in seconds (0.05..3600); rescales all
  key times so the last key lands at `S` (e.g. keys at 0/1.5/3 with `--seconds 0.34` → 0/0.17/0.34
  for a 4-frame clip at 12 fps). In-app the Duration slider (2..120 s) does not rescale keys; time
  past the last key holds its pose.
- `--anim DIR` (alias `--anim-frames DIR`) — CLI animation export (world mode, requires
  `--path-keys`): renders `max(1, round(duration × fps))` frames with the still pipeline at the
  current output settings (`--size`, `--format`, `--renderer raster|pathtrace`, `--pt-samples`,
  `--samples`, `--template`, `--credits/--logo/--mark`, `--transparent`, `--aspect`) into
  `DIR/frame-0001.<ext>`... (frame `i` is sampled at `t = i / fps`, clamped to the duration; the
  animation clock is still clock + frame time so clouds/water drift along the clip). Prints
  `anim: N frames (F fps, S s, WxH, fmt) -> DIR`, `anim: frame i/N -> path (M ms)` per frame and
  `anim frames saved: DIR (N frames, X ms)`; exits 0 (5 on any frame failure). Template, size and
  format defaults are exactly the still defaults (Clean / aspect default size / PNG). Cannot be
  combined with `--render` or `--batch`.
- `--video OUT.mp4` — after the frames are written, encode them via ffmpeg (argv spawn, no shell)
  to H.264 MP4 (`-framerate FPS -i <dir>/frame-%04d.<ext> -c:v libx264 -pix_fmt yuv420p -crf 18
  -movflags +faststart`). With `--anim DIR` writes `OUT.mp4`; alone uses
  `<out>/anim-cli-<stamp>/` for frames and writes `OUT.mp4`; ffmpeg is `VOXEL_FFMPEG` when set to
  an existing file, else `ffmpeg.exe` found on PATH (`std.sys.which`). Prints
  `video: wrote OUT (N frames @ F fps, X ms)`; missing ffmpeg or a non-zero ffmpeg exit prints
  `error: video: ...; frames kept in DIR` and exits 5 (frames stay on disk). Cannot be combined
  with `--render` or `--batch`.
- `--fps N` — animation frame rate 1..120 (default 24; the Studio FPS cycle offers 12/24/30/60).
- `--studio` — start in Studio mode (48 px rail + 320 px panel over the world) instead of Quick.
- `--home` — force the home screen (Open a Minecraft world card) even when settings.json has a
  usable `last_world`; explicit `--world` and `--demo` still win. Works with `--frames N` /
  `--headless` (the home loop respects both).
- `--no-settings` — skip loading and saving `%LOCALAPPDATA%\Voxel\settings.json` and
  `%LOCALAPPDATA%\Voxel\materials.json` (deterministic captures/smoke runs). Without it the app
  loads `settings.json` + material rules on startup and writes them when a persisted setting /
  rule changes and on exit; CLI flags override loaded settings. Also disables `last_world` /
  `recent_worlds` (no recents, no reopen, home unless `--world`/`--demo`).
- `--mat RULE` — per-block / per-zone material override rule (repeatable, world mode; see
  "Material overrides (M15)"): `SELECTOR:key=value,...`, e.g.
  `--mat "blue_stained_glass:class=water,scope=connected,at=500,70,900"` (flood-fills the seed's
  block state at load) or `--mat "lantern:intensity=4,radius=24,scope=single,at=10,64,20"`.
  Selector = block name or `*` pattern (`*stained_glass*`, `*_glass`, `blue_*`, `*`), optional
  `minecraft:` namespace. Keys: `class=auto|water|glass|ice|emissive|metal|foliage|snow|stone`,
  `scope=world|single|connected|box` (default `world`), `at=x,y,z` (required for single /
  connected seed), `box=x0,y0,z0,x1,y1,z1` or `x0=..,y0=..,z0=..,x1=..,y1=..,z1=..` (box),
  `texture=NAME` (`minecraft:water_still` or `block/water_still`), `tint=r,g,b` (vertex-tint
  multiplier 0.05..4 each), `color=r,g,b` (emissive light colour), `power=P` (0.05..10 base-power
  multiplier), `intensity=I` (0.05..8 local-light multiplier), `radius=R` (0..64 blocks), `off`
  (rule created disabled). CLI rules are appended after persisted `materials.json` rules so they
  win aspect by aspect; connected scopes flood-fill the loaded region once at load (seed air or
  missing → exit 2); bad syntax → exit 2 with a message.
- `--demo mesh|gradient` — demo modes, unchanged (no UI drawn; mesh demo renders through the
  HDR/post chain). Still reachable from the home card via **Try the demo scene** (uploads the
  demo atlas + platform/props meshes into the running window and switches to the mesh demo).
- `--theme dark|light` — explicit UI theme override for this run (CLI > settings `theme` >
  `system`). `system` resolves through `gpu.system_light_theme()` (`AppsUseLightTheme`):
  1 → Light palette, 0 / -1 → Dark palette; explicit `dark`/`light` always wins. The OS value
  is read once at startup and re-read at the 2×/s title cadence while appearance is `system`
  (live OS theme changes switch the UI without a restart). Home screen and world UI share the
  same resolution.
- `--aspect A` — initial output frame, one of the six presets: `16:9` (default full viewport,
  no guide, Clean template, 3840×2160), `1:1` (square guide, Gallery template, 2048×2048),
  `4:5` (portrait guide, Clean, 2160×2700), `3:2` (landscape guide, Clean, 3240×2160), `9:16`
  (tall guide, Clean, 2160×3840), `2.39:1` (scope crop band, Cinema, 3840×1608). Lenient
  aliases (`16x9`, `square`, `portrait`, `landscape`, `vertical`/`tall`/`story`, `2.39`/`2.35`/
  `scope`/`cinema`) are accepted by `resolve_aspect_arg` (settings + CLI).
- `--recipe ID` — apply a one-click recipe bundle before any other explicit CLI flag: ids
  `diorama_card`, `cinematic_vista`, `close_up_portrait`, `night_hub_poster`, `snow_postcard`,
  `ocean_view`, `vertical_story` (or display names / keywords). Precedence: **CLI flag >
  `--recipe` bundle > loaded settings > defaults**; explicit `--preset`/`--filter`/`--fx`/
  `--aspect`/`--template`/`--size`/`--time`/`--elev`/`--azimuth` flags override the matching
  recipe facet afterwards (`--preset` also resets the recipe's filter/FX/tweaks via `set_look`).
- `--shot N` — Find a shot: after the startup region load, frame the orbit camera on candidate
  N (1-based, top 5). Exits 2 if the loaded region has fewer candidates. Requires `--world`.
- `--preset ID` - initial look (22 rigs, see "Expanded look presets (M20)"; ids or labels,
  case/space/hyphen-insensitive): Featured `golden_hour` (default), `clean_daylight`, `blue_hour`,
  `starry_night`, `snowfall`, `snow_spires`, `ocean_aerial`, `mirror_palace`, `diorama_white`,
  `golden_aerial`, `pastel_dream`, `moonlit_hub`; Classics `vanilla_morning`, `clear_noon`,
  `sunset_drama`, `artemis_night`, `aurora_night`, `dark_peaks`, `winter_overcast`,
  `neon_night`, `neon_city`, `noir`. Selecting a preset resets the camera filter to its default
  (`natural`, or `golden_warm` for `mirror_palace` / `golden_aerial` / `sunset_drama`) and the
  FX layer to off (`+ Effect`, i.e. the preset's own baseline FX values). An explicit `--preset`
  also suppresses the world-mood look suggestion for the session.
- `--suggest on|off` - world-mood look suggestion display (default `on`): `off` hides the Quick
  "Suggested: <look>" chip and the Studio "Apply suggestion" button (`--preset` / `--recipe` also
  mute it); the `suggested look: ...` load-log line still prints. Bad values exit 2.
- `--filter ID` — camera filter override applied after the preset: `natural`, `golden_warm`,
  `portrait_400`, `tungsten_800`, `vivid`, `mono_classic`, `noir`, `pastel_dream`, `pro_mist`,
  `vintage_90s` (ids or labels, case-insensitive). Applies live and to stills.
- `--elev DEG` - initial orbit camera elevation in degrees, -5..85 (default 38; low values like
  `10`/`12` show the sky above the terrain for sky/night captures).
- `--azimuth DEG` - initial orbit camera azimuth in degrees, -360..360 (default 41.25 ≈ 0.72 rad).
  The sun is ~100° off-screen at the default azimuth in Golden Hour; pass `--azimuth 184` with a
  low `--time` (sunset sun sits at ~94° azimuth) to face the sun for god-ray/backlit captures.
- `--camera orbit|fly|iso` - initial camera mode (default `orbit`: perspective orbit around the
  pivot; `fly`: free 6-DOF camera; `iso`: orthographic orbit around the same pivot, `iso_size`
  default 60 blocks). Also accepts `isometric`.
- `--center X Z` - start the loaded region and the camera pivot centered on world block
  coordinates X Z (integers; pivot Y stays at the player/spawn Y).
- `--center-chunk CX CZ` - start the loaded region around chunk (CX, CZ); pivot at the chunk
  center `(CX*16+8, pivotY, CZ*16+8)`.
- `--fly X Y Z` - Fly camera start position in integer world block coords; implies
  `--camera fly` unless overridden and looks toward the region/world pivot. Without
  `--center`/`--center-chunk` the initial region is centered on the fly position's chunk.
- `--time H` - custom time of day in hours (decimal `17.8` or `HH:MM` `17:48`), equivalent to
  dragging the Light slider: keeps the preset's backdrop/clouds/grade/emissive/leaf/god-ray
  values but drives sun/sky/fog/exposure/moon/stars from `time_rig(H)`.
- `--lights on|off` - `off` uploads no local lights (pools disappear) and zeroes
  `godray_intensity` for an A/B comparison; vertex emissive glow and leaf translucency stay on.
  Default `on`.
- `--particles MODE` (alias `--weather MODE`) - atmosphere/weather particle override for A/B
  captures: `on`/`rig` (default, use the preset rig), `off`/`none`/`clear` (zeroes
  `particle_kind`/`particle_amount`), `snow`, `dust` (dust motes/sparkles; also `dust_motes`,
  `sparkles`), `embers` (also `ash`). Forcing a kind on a rig with zero amount lifts amount to
  0.45 so it is visible; applies live and to stills (`parse_particle_arg` /
  `apply_particle_override` in `app/app.blood`).
- `--fx MODE` - finishing FX layer override after the preset/filter, same as clicking the
  Quick `+ Effect` chip: `off` (default, no layer override: the preset's baseline FX values
  stay), `flare`, `leak`, `star` or `all` (flare + leak + star). Switching a layer on raises its
  param to a floor (flare `max(base, 0.75)`, leak `max(base, 0.6)`, star `max(base, 0.7)`);
  applies live and to stills (`resolve_fx_arg` / `apply_fx` in `app/quick_mode.blood`).
- `--style SPEC` - stylised effect-card override (see "Stylised effect cards (M19)"):
  `KIND[,AMOUNT[,PARAM]]` with `KIND` `off`/`none`, `cel`/`toon`, `pixelate`, `posterize`,
  `halftone`, `dither`, `crt`, `rgb_split`, `sketch` (case-insensitive, ids or aliases);
  `AMOUNT`/`PARAM` are 0..1 and clamp (omitted: 0.8 / per-card default), e.g. `--style cel`,
  `--style pixelate,0.9,0.25`, `--style off`, `--style rgb_split,1.0,0.55`. Bad kind / garbage
  numbers / too many parts print an error and exit 2. Works live and in stills (raster + PT),
  recipes reset the card to None unless `--style` is given (CLI > recipe > settings).
- `--style-color R,G,B` - ink/outline colour for the active card (Cel outlines, Halftone dots,
  Sketch strokes), display sRGB either as 0..1 floats (`1,0.62,0.1`) or 0..255 bytes
  (`255,158,26`); default black; bad values exit 2. Resolved per-card outline presets live in
  Studio (`style_outline` is persisted; a custom `--style-color` is session-only).
- `--render PATH` - **CLI render mode** (world mode only): after the load report and 3 warm-up
  frames (or `--frames N` when smaller), renders one offscreen still of the current
  camera/look/time, writes the encoded image (PNG / JPG / WebP — see `--format`) to PATH, prints
  `still saved: <path> (WxH, samples N, N ms)`, prints the normal summary and exits 0 (exit 2
  on bad arguments, 5 if the still render/write fails).
- `--samples N` — accumulation / supersampling samples, 1..32 (default 1; exit 2 otherwise). N
  sub-pixel Halton(2,3)-jittered sub-frames are rendered through the full still pass chain and
  averaged in linear light (sRGB decoded per sample, averaged, encoded back) with coverage alpha
  averaged alongside; `1` is the unjittered direct path (identical to the legacy still). Ignored for
  path-traced stills (PT accumulates `pt_samples` on the GPU).
- `--renderer raster|pathtrace` (alias `--pathtrace`) - offscreen still renderer (default
  `raster`). `pathtrace` uses the DXR 1.1 path tracer (see Path-traced stills below); the live
  viewport stays raster. Unsupported adapters / `VX_NO_DXR=1` print a note and fall back to raster
  (exit 0).
- `--pt-samples N` - path-traced accumulated samples per pixel, 1..512 (default 32; exit 2
  otherwise).
- `--pt-bounces N` - path-trace bounces, 1..4 (default 2; exit 2 otherwise).
- `--pt-denoise on|off` - path-trace à-trous edge-avoiding denoiser (default on; aliases
  1/0, true/false, yes/no; exit 2 otherwise). Only affects PT stills; `off` renders raw
  accumulation (noisy at 16–32 spp).
- `--format png|jpg|webp` — still file format (default: inferred from the `--render` / `--batch`
  path extension `.jpg`/`.jpeg`/`.webp`, else loaded settings, else PNG; exit 2 on other
  values). JPG is baseline 4:4:4 at `--quality` (alpha discarded; transparent mattes flattened
  over white); WebP is lossless VP8L (`pkg/image` encoder takes no quality; keeps alpha).
- `--quality Q` — JPG quality 1..100 (default 92; exit 2 otherwise).
- `--transparent` — transparent-background alpha matte for stills (`backdrop_kind = 4`: sky
  alpha 0, world/water coverage alpha 1, FXAA/DOF carry partial coverage); PNG/WebP keep RGBA.
- `--batch DIR` — CLI batch render (world mode only): renders all 7 recipes (each at its own
  aspect/template/camera/look, with per-recipe emissive light selection) into DIR as
  `<n>-<recipe-id>.<ext>` (1-based canonical recipe index, e.g. `5-ocean_view.png`), respecting
  `--format --quality --samples --transparent --size` (or `--batch-size`) and `--template`.
  Prints `batch: <n>/7 <recipe> -> <path> (<ms> ms)` per file and
  `batch done: 7 files in X ms`; exits 0 (5 on failure). `--batch` cannot be combined with
  `--render`; the pre-batch look/camera/frame is restored before exit (settings.json keeps the
  user's state).
- `--batch-recipes a,b,c` — subset of recipes for `--batch` (lenient ids/labels, order kept,
  duplicates skipped, exit 2 on unknown/empty); canonical indices keep file names stable.
- `--batch-size WxH` — override the size of every batch still (same effect as `--size` for a
  batch).
- `--headless` — create the window hidden (`VX_APP_HIDDEN`; never shown/focused). Works with
  `--render`, `--batch` and `--frames`; the frame pump and offscreen still paths are unchanged,
  so output is byte-identical to a windowed run (verified by SHA-256 with `--clock`).
- `--clock S` — override the animation clock (seconds, >= 0) for stills so cloud drift, water
  ripples, particles and film grain are deterministic (default: live elapsed time). Used for
  reproducible A/B and windowed-vs-headless checks.
- `--size WxH` — still target size, 1..8192 per side (default follows `--aspect`: 3840×2160 for
  16:9, 2048×2048 for 1:1, 2160×2700 for 4:5, 3240×2160 for 3:2, 2160×3840 for 9:16, 3840×1608
  for 2.39:1). Applies to both `--render` and the in-app Render 4K / F9 path.
- `--template clean|gallery|cinema` — still frame template (default follows `--aspect`: 1:1 →
  `gallery`, 2.39:1 → `cinema`, 16:9/4:5/3:2/9:16 → `clean`).
- `--credits "TITLE | BY AUTHOR"` — credits text drawn bottom-left in stills (gallery defaults to
  the placeholder `credits` when omitted).
- `--logo PATH` — logo image (PNG/JPEG/etc., decoded through `pkg/image`, downscaled to ≤ 512 px
  on the long edge) drawn bottom-right in stills; in-app the logo also applies to the Render 4K /
  F9 stills. Missing/unreadable files exit 2 before the window is created.
- `--mark "text"` - text drawn bottom-right when no `--logo` image is given (gallery defaults to
  the placeholder `logo`). Clean/Cinema stills draw credits / mark only when the text differs
  from the `credits` / `logo` placeholder (the default state keeps clean stills unchanged);
  Gallery always draws them (empty text falls back to the placeholder). `--credits`, `--mark`
  and `--logo` now populate the persisted `QuickState` branding fields, so F9 / Render still /
  batch / animation frames / CLI `--render` all use the same state.
- `--logo-scale S` / `--logo-opacity S` - logo (and mark text) size 0.5..2.0 (default 1.0) and
  opacity 0.1..1.0 (default 1.0); `--credits-scale S` / `--credits-opacity S` - credits font
  size 0.6..1.6 (1.0) and opacity 0.3..1.0 (1.0). Persisted in settings (`logo_scale`,
  `logo_opacity`, `credits_scale`, `credits_opacity`).
- `--lens-dirt N` - procedural display-space lens dirt strength 0..1.2 (default 0 = off;
  persisted as `lens_dirt`). Multiplied by bright display areas so dust specks / soft smudges /
  two fine scratches only glint in highlights.
- `--overlay-image SPEC` - user overlay image composited over the rendered frame (live, raster
  stills, DXR PT stills, batch, animation frames): `PATH[,OPACITY[,BLEND[,FIT]]]` where OPACITY
  is 0..1, BLEND is `normal|screen|add|multiply|overlay|softlight` and FIT is
  `fit|fill|stretch` (defaults `1.0`, `normal`, `fit`). Images decode through `pkg/image`
  (PNG/JPG/WebP/BMP) and downscale so the longest edge is <= 2048 px. The path and the
  opacity/blend/fit values persist in settings (`overlay_image`, `overlay_opacity`,
  `overlay_blend`, `overlay_fit`) and reload at startup when the file still exists; a bad
  explicit overlay image exits 2. Separate `--overlay-opacity N`, `--overlay-blend B`,
  `--overlay-fit F` override the saved values (inline SPEC fields win over the separate flags).
- `--overlay-fit fit|fill|stretch` - overlay image fit: Fit (contain, centred, nothing drawn
  outside the image), Fill (cover, centre crop), Stretch (full frame).
- `--out DIR` - in-app still output directory (default `%USERPROFILE%\Pictures\Voxel`); useful
  for tests. `--render PATH` uses PATH directly and ignores `--out`.
- `--save-shot NAME` - capture the current state (world/demo + all other startup flags: look,
  filter, effect card, LUT, grade, camera, branding, overlay, lens dirt, FX emitters, aspect,
  template, size, format, clip, custom card) as named shot NAME in `%LOCALAPPDATA%\Voxel\shots.json`
  (env `VOXEL_SHOTS_PATH` overrides the file). Matching name (case-insensitive) updates in place;
  prints `saved shot 'NAME' (N in <path>)`; exits 0 right after saving unless a render/run target
  (`--render`, `--batch`, `--anim`, `--frames`) is also given. Missing/empty NAME exits 2.
- `--use-shot NAME` - load a saved shot at startup. Precedence: defaults -> settings ->
  `--use-shot` -> explicit CLI flags (so CLI flags tweak the loaded shot); uses the shot's
  stored world folder when no `--world`/`--demo`/`--home` is given; unknown name exits 2 with
  the available names.
- `--render-shot NAME DIR` - headless one-shot render of saved shot NAME into
  `DIR/<safe-name>.<ext>` using the shot's own camera/look/style/aspect/template/size/format/
  branding; explicit `--samples`/`--renderer`/`--pt-*`/`--clock` override; world = `--world`
  or the shot's stored world folder (else exit 2). Byte-identical to `--use-shot NAME --render`
  at the same `--clock`.
- `--render-all-shots DIR` - render every saved shot into `DIR` (one `shot:` line per shot +
  `shots done: N files in N ms`); world = `--world` or the first shot's stored world folder;
  empty list prints a note and exits 0.
- `--list-shots` - print saved shot names + summaries from `shots.json` and exit 0.
- `--shot N` remains the Find-a-shot candidate flag (unaffected by named shots).
- `--frames N`, `--w N`, `--h N`, `--adapter N`, `--tearing`, `--help` as before. `--frames N`
  still renders the UI each frame and exits with code 0; ESC / `WM_CLOSE` exit; the title bar
  refreshes ~2×/s (`Voxel · <short adapter> · <fps> fps`).

## Quick mode (world mode)

Layout follows `docs/ui-drafts.md` "Draft 1 — Quick mode", scaled to the live client size
(read from `Resize` events / `App.stats()`):

- **Top bar (48 px, surface1 + bottom hairline):** 20 px amber mark (rounded tile + dark cut-out
  + amber core), "Voxel" wordmark (15 px semibold), world chip "Christmas Island ▾" (quiet
  chip), look chip (active accent hairline; click cycles the 8 rigs Golden Hour → Clean Daylight
  → Blue Hour → Starry Night → Diorama White → Snow Spires → Pastel Dream → Noir → …), plain-text `Quick` (text1 medium) / `Studio` (text3), amber
  `Render 4K` primary button (hover `accent_hover`, press flash `accent_pressed`), `⋯`
  overflow glyph.
- **Canvas chips (over the viewport, 28 px tall, radius 6, surface2 @ 90% alpha):** top-left
  camera mode + control hint: Orbit `Orbit · RMB orbit · Shift+RMB pan`, Fly
  `Fly · WASD move · RMB look · Q/E up/down · <N> b/s` (move speed from the wheel), Iso
  `Iso · RMB orbit · wheel zoom`; top-right **Find a shot** chip — label `Find a shot` (no
  candidates), `Find a shot ▾` (candidates available, none applied), `Shot i/N ▾` after applying
  one, accent hairline + text1 once a candidate is applied; clicking cycles the candidates
  (`next_shot`, see "Find a shot" below) and a toast in the status bar shows
  `"<Block Name> · N blocks"`.
- **Frame guide (Quick mode only; Studio skips it):** 16:9 is the full viewport (no dim, no
  guide). Every other aspect draws the centered aspect frame inside the band between the top
  bar and the dock band: the canvas outside `frame_rect` is dimmed with black 55% (left/right
  for narrower aspects 1:1, 4:5, 3:2, 9:16; top/bottom for the wider 2.39:1 crop band), a 1 px
  white 59% hairline sits inset 3% of the frame's shorter side, and "credits" / "logo"
  placeholders sit bottom-left / bottom-right inside the frame.
- **Bottom dock (44 px tall, centered, bottom edge 56 px above the window bottom = 28 px above
  the status bar, surface1, 1 px hairline, radius 14, no shadow):** **recipe chip** (shows the
  current recipe name; clicking advances Diorama Card → Cinematic Vista → Close-up Portrait →
  Night Hub Poster → Snow Postcard → Ocean View → Vertical Story and applies the bundle; accent
  hairline while the applied recipe's look + aspect are still in effect), `Light` label +
  slider (124 px track, 4 px track, accent fill, 12 px knob) + `HH:MM` readout, **filter chip**
  (cycles the 10 camera filters Natural → Golden Warm → Portrait 400 → Tungsten 800 → Vivid →
  Mono Classic → Noir → Pastel Dream → Pro-Mist → Vintage 90s), **aspect chip** (cycles all six
  aspects 16:9 → 1:1 → 4:5 → 3:2 → 9:16 → 2.39:1 → 16:9; label `16:9 ▾` / `1:1 ▾` / `4:5 ▾` /
  `3:2 ▾` / `9:16 ▾` / `2.39:1 ▾`, active accent hairline whenever non-16:9), **FX chip** (cycles
  the finishing FX layer Off → Flare → Leak → Star → All → Off; labels `+ Effect` (off),
  `FX: Flare`, `FX: Leak`, `FX: Star`, `FX: All`; active accent styling when on; chip width is
  re-measured from the current label), `Logo`.
- **Status bar (28 px, surface1 + top hairline):** left `<short adapter>    <client w> ×
  <client h>    <fps> fps` built from the real adapter name, client size and the measured
  frame rate (~0.5 s window, rounded); right `Auto quality: High`.

### Interactions

- **Camera modes** (`Tab` or `C`, toggles only on the non-repeat keydown; Orbit → Fly → Iso →
  Orbit; `--camera` sets the start mode; held keys clear on every switch):
  - **Orbit** (default) — perspective orbit around `pivot` (initial = player/spawn, or
    `--center`): azimuth 0.72 rad, elevation 38°, distance 40 blocks (the M4 Golden Hour
    framing, static — no auto-orbit). RMB (or MMB) drag orbits with relative mouse capture
    (`App.set_mouse_capture(true)` + `App.mouse_delta()`: dx → azimuth `- dx*0.0045` rad, dy →
    elevation `- dy*0.25°` clamped −5°..85°); Shift + RMB/MMB drag pans the pivot in the
    camera's screen plane (grab-the-world: drag right moves the pivot left, drag down moves it
    up; blocks/px = `2*distance*tan(22.5°)/720`, so it feels 1:1 at the pivot; pivot Y clamped
    to base ±60 blocks); wheel zooms distance `- (delta/120)*3.5`, clamped 12..120 blocks.
  - **Fly** — free 6-DOF camera `(fly_pos, fly_yaw, fly_pitch)` (pitch clamped ±89°). RMB hold
    captures the mouse for relative look (dx → yaw `+ dx*0.0025` rad, dy → pitch
    `- dy*0.0025`); `W`/`S` move along the horizontal look direction, `A`/`D` strafe, `Q`/`E`
    down/up (diagonals normalized); Shift = ×4 boost, Ctrl = ×0.25 slow; movement works whether
    or not RMB is held. Wheel changes move speed (2..120 blocks/s, default 20; shown in the
    chip). Switching Orbit → Fly places the camera at the old orbit eye with yaw/pitch looking
    at the old pivot; switching Fly → Orbit (or Iso) puts the pivot 30 blocks ahead of the fly
    camera (Y clamped ±60) and derives azimuth/elevation/distance from the eye–pivot vector so
    the view direction is preserved. Fly → Iso paths through the same pivot derivation.
  - **Iso** — orthographic orbit around the same `pivot`/azimuth/elevation: ortho height
    `iso_size` blocks (default 60, wheel changes it 20..200, ±6 per notch; horizontal extent =
    `iso_size * aspect`), eye pulled back 320 blocks along the view direction (near 1, far 900,
    D3D 0..1 depth), while shading/fog/LOD use the orbit eye at `distance` so fog and speculars
    read like Orbit. RMB orbits, Shift+RMB pans (blocks/px = `iso_size/720`), wheel zooms.
  - **Home** — cycles the focus spawn → player → spawn (reads spawn/player from level.dat;
    without an embedded player tag it stays on spawn). Fly moves the camera there (+1.6 eye
    height), Orbit/Iso moves the pivot (+0.5 Y, clamped); if the target is far away the region
    streams in around it on the next frame.
  - **`[` / `]`** — time −/+ 1 hour (Shift: 10 min), wrapped 0..24; calls the same custom-time
    path as the Light slider so the look chip flips to `Custom ▾`.
  - **`K`** — capture the current camera as a path key at the playhead (`Shift+K` removes the last
    key); **`L`** — play / pause the camera path preview (loops at the Duration). Keys do not
    conflict with Fly movement (WASD/QE) or modifier shortcuts. While playing / previewing, a
    `Path 3.2s / 12.0s` chip (accent hairline + dot when live) sits below the camera chip and a
    timeline pill (track, key ticks, playhead) sits bottom-center of the viewport; both hide when
    the path is empty.
  - **`H`** — toggle hiding the UI/overlays (world only, no frame guide or chips; window
    title and fps keep updating). **Esc** clears held keys, drags and mouse capture (never
    quits); focus loss also clears held keys and releases capture.
- **Wheel** — mode dependent: Orbit zoom distance 12..120, Iso ortho height 20..200, Fly move
  speed 2..120 blocks/s.

### Region streaming (D4 first stage)

- The loaded region is `radius` chunks around a center chunk (`--radius 0..8`, default 4;
  `region_cx`, `region_cz`). `load_region` decodes, scans (emissive candidates near the camera
  focus, water/metal/shots), bakes, meshes in parallel and uploads into one reusable
  `RegionState`; before each reload it destroys the old GPU meshes/texture array and clears the
  mesh/origin/light-candidate/shot-candidate buffers (no per-reload growth). It prints a concise
  line on every load/reload: `region: center chunk (cx, cz), N chunks, M quads, T trans quads,
  W water, K metal, E emissive, decode .. ms, bake .. ms, mesh .. ms, upload .. ms (R ms)` plus
  the `shots:` candidate lines and, after reloads, refreshes the Find-a-shot list.
- **Trigger:** each frame the camera focus (Fly position; Orbit/Iso pivot) is compared with the
  center chunk's world center; if the horizontal distance exceeds `(radius*16) - 24` blocks
  (floored at 8; radius 4 → 40, radius 5 → 56) and the focus is in a different chunk, the
  region synchronously reloads around the focus point's chunk. The camera never moves during a
  reload; view/look/preset/filter/time/selection state is kept. The shadow frustum anchor
  follows the new region center chunk after a reload (on the initial load it stays at the
  camera pivot, so existing stills are unchanged).
- **Timing (CardyCraft, RTX 3060 Laptop, radius 5, 121 chunks):** initial load 555 ms (decode
  91, bake 15, mesh 61, upload 279); reloads 524–746 ms (decode 66–116, bake 11–16, mesh 50–68,
  upload 193–364). It is a synchronous hitch (no async/prefetch yet).
- **Memory:** private bytes measured over a 38 s radius-5 run with 11 reloads while flying:
  407.2 MB baseline → 408.5 (5 s) → transient 742.8 sampled mid-reload (old + new region CPU
  copies coexist) → 408.5 (15 s) → 406.5 (20 s) → 374.2 (25 s) → 373.9 (30 s) → 338.6 MB after
  8 s idle; flat/bounded, no growth per reload or per frame.
- **Light slider** — press/drag maps mouse x to 0..24 h, switches lighting to `time_rig(t)`
  (day arc 58° at noon, night dip −32° at midnight; warm low sun → white noon → dim blue
  moonlit night) and updates the world live every frame. The look chip label becomes
  `Custom ▾` while a dragged time is active; clicking the look chip returns to preset lighting
  and moves the slider/readout to that preset's `time_hours` from `scene.builtin_presets()`.
- **Look chip** - cycles the 22 preset rigs (the 8 original rigs below are unchanged; the 14
  new looks are documented in "Expanded look presets (M20)") and maps each to a `SceneParams` rig:
  - **Golden Hour** (default): existing `gpu.golden_hour_sun_dir()` values, clouds altitude
    120 / thickness 55 / cover 0.40 / speed 0.55, dust particles `2 / 0.28 / 1.0 / 0.7 / 0.2`,
    bloom 0.22 @ threshold 1.0, saturation 1.05, contrast 1.04, warmth 0.03, vignette 0.08.
  - **Clean Daylight**: noon preset, clouds 130 / 70 / 0.45 / 0.50, dust
    `2 / 0.18 / 0.9 / 0.6 / 0.1`, bloom 0.15 @ 1.10, subtle grade.
  - **Blue Hour**: low warm rim, cool twilight sky/fog, exposure 0.78, ambient 1.25, clouds
    125 / 55 / 0.45 / 0.45, dust `2 / 0.16 / 1.0 / 0.6 / 0.15`, bloom 0.20 @ 0.95, slight moon
    0.35 + stars 0.35.
  - **Starry Night**: sun below the horizon, moon at ~6° up-left of the default view, stars
    1.0, clouds 130 / 50 / 0.12 / 0.35, dust `2 / 0.14 / 1.0 / 0.5 / 0.2`, bloom 0.25 @ 0.95,
    vignette 0.15, dim blue ambient-only night, exposure 1.10, ambient 1.65, no key shadow.
  - **Diorama White**: StudioWhite backdrop (2.05, 2.05, 2.10 linear), white mist cloud sea
    at the build base (density 1.2, base = pivot Y − 2.5, falloff 2.0, cool-white mist colour),
    no clouds (0 / 0 / 0 / 0) and no particles (kind 0 / amount 0), clean neutral-warm grade,
    exposure 0.60, soft sun, bloom 0.08, fog white/off (range 2.5×/5× radius), DOF off,
    tilt-shift 0.35.
  - **Snow Spires**: overcast cool daylight — low soft sun (14°, dim cool key), cool ambient
    1.25, dense cloud slab 110 / 85 / 0.82 / 0.60, falling snow particles
    `1 / 0.65 / 1.1 / 0.9 / 0.75` (heavy big-soft-bokeh discs), low mist (0.45 @ pivot − 8,
    falloff 10), bloom 0.10, saturation 0.94, warmth −0.04, fog cool white, DOF/tilt off.
  - **Pastel Dream**: pastel Gradient backdrop (lavender top → pink bottom, sky/clouds skipped),
    clouds 120 / 50 / 0.35 / 0.40 kept on the rig, pink sparkle/dust particles
    `2 / 0.45 / 1.2 / 0.8 / 0.55`, lifted low-contrast grade (lift 0.06, contrast 0.88,
    sat 0.95, warmth 0.06), bloom 0.30, mist 0.35, macro DOF on (aperture 0.55, max blur
    9 px @720p, focus on the orbit target) + subtle tilt-shift 0.15.
  - **Noir**: mono (mono 1.0) high contrast 1.22, low backlight rim sun (10° behind the build),
    clouds 115 / 70 / 0.55 / 0.50, dust `2 / 0.38 / 1.0 / 0.6 / 0.2`, bloom 0.38 @ 0.85,
    halation 0.55, vignette 0.35, grain 0.12, low mist, subtle DOF (aperture 0.35, max blur
    5 px), mono high-contrast grade.
  Particle tuple order: kind / amount / size / speed / bokeh. `time_rig` defaults to cloud
  slab `128 / 64` cover 0.32 speed 0.35 and dust `2 / 0.20 / 1.0 / 0.6 / 0.15`; `time_in_rig`,
  `apply_filter` and `rig_to_params` copy/preserve these fields like the other rig values.
  Emissive / foliage / god-ray values per rig (`emissive_gain`, `leaf_translucency`,
  `godray_intensity`, `godray_decay`): Golden Hour `1.0 / 0.60 / 0.45 / 0.93`; Clean Daylight
  `1.0 / 0.45 / 0.12 / 0.94`; Blue Hour `1.0 / 0.40 / 0.30 / 0.92`; Starry Night
  `1.4 / 0.15 / 0.25 / 0.92`; Diorama White `0.8 / 0.35 / 0.0 / 0.90`; Snow Spires
  `1.0 / 0.35 / 0.10 / 0.94`; Pastel Dream `0.9 / 0.50 / 0.20 / 0.92`; Noir
  `1.0 / 0.30 / 0.60 / 0.94`. `time_rig` uses `1.0 / 0.50 / 0.15 / 0.92`, and `time_in_rig`
  keeps the preset's four values while taking the time-of-day lighting.
  Finishing FX values per rig (`lens_flare / leak / leak_phase / star_filter`): Golden Hour
  `0.50 / 0.12 / 0.37 / 0.15`; Clean Daylight `0.35 / 0.04 / 0.37 / 0.10`; Blue Hour
  `0.25 / 0.10 / 0.55 / 0.30`; Starry Night `0.20 / 0.06 / 0.37 / 0.55`; Diorama White
  `0 / 0 / 0.37 / 0` (all FX off → composite skips every FX tap, card unchanged); Snow Spires
  `0.15 / 0.08 / 0.62 / 0.12`; Pastel Dream `0.45 / 0.45 / 0.18 / 0.35`; Noir
  `0.40 / 0.25 / 0.75 / 0.25`. `time_rig` defaults to `0.45 / 0.12 / 0.37 / 0.15`;
  `time_in_rig`, `apply_filter`, `apply_world_params` and `rig_to_params` preserve/copy them
  like the other rig fields.
  The Light slider inside the current rig takes the sun/sky/fog/exposure/moon/stars from
  `time_rig(t)` while keeping the preset's backdrop, mist, DOF/tilt-shift, clouds, grade and
  filter (`time_in_rig`; label becomes `Custom ▾`); for non-sky backdrops the preset's fog
  colour/range is kept so haze never greys the backdrop. Selecting a preset resets the filter
  chip to that preset's default (`natural`).
- **Filter chip** — cycles the 10 camera filters and applies the selected `FilterSpec` live via
  `apply_filter(current_rig, spec)` (see `app/filters.blood`): `Natural` (no-op), `Golden Warm`,
  `Portrait 400` (warm, lifted, low contrast, halation 0.25, grain 0.05), `Tungsten 800` (cool
  greenish tint, halation 0.35), `Vivid` (sat 1.25, contrast 1.10), `Mono Classic` (mono 1.0,
  contrast 1.08, grain 0.12), `Noir` (mono 1.0, contrast 1.22, vignette 0.35, grain 0.15),
  `Pastel Dream` (lift 0.12, sat 0.90, bloom ×1.5, low contrast), `Pro-Mist` (bloom ×2.0,
  lift 0.08, contrast 0.94), `Vintage 90s` (warmth +0.10, lift 0.10, sat 0.85, grain 0.20,
  vignette 0.20). Merge rules: bloom/sat/contrast/exposure/tint/gamma multiply; warmth,
  lift, vignette, halation and grain add (clamped); mono takes the max. Filters are applied to
  live frames and stills and never change backdrop/mist/DOF.
- **Recipes** (Quick recipe chip, Studio → Look → Recipes grid, `--recipe ID`) — one-click
  bundles applied by `QuickState.apply_recipe`: `set_look` (resets filter/FX/time/tweaks),
  then the recipe's filter, FX layer, aspect, still template (explicit pick), optional custom
  time override, orbit framing (azimuth/elevation/distance), FOV, and its tweaks
  (`LookTweaks`: DOF on/aperture/max blur, tilt-shift, water reflection, particle kind/amount,
  lens flare, exposure multiplier) and the **clip region** (only `diorama_card` enables it:
  cylinder r=24 around the pivot, bottom offset −14, top offset +30; every other recipe sets
  clip off). One-shot bundle: manual look/filter/aspect edits afterwards leave the remaining
  recipe bits alone (switching a look preset manually keeps the current clip — clip is a world
  framing control; recipes set it explicitly). The 7 bundles:

  | # | id / chip | look | filter | FX | frame | template | camera / time | tweaks |
  |---|---|---|---|---|---|---|---|---|
  | 0 | `diorama_card` Diorama Card | `diorama_white` | natural | off | 1:1 | Gallery | elev 22, az 41.25, dist 68, fov 45 | tilt-shift 0.35; clip cylinder r=24, Y −14..+30 (floating cut-out island) |
  | 1 | `cinematic_vista` Cinematic Vista | `golden_hour` | golden_warm | Flare | 2.39:1 | Cinema | time 17.8, az 184, elev 12, dist 42, fov 45 | lens flare 0.95 |
  | 2 | `close_up_portrait` Close-up Portrait | `clean_daylight` | portrait_400 | off | 16:9 | Clean | elev 16, dist 18, fov 38 | DOF on, aperture 0.85, max blur 8 |
  | 3 | `night_hub_poster` Night Hub Poster | `starry_night` | natural | Star | 1:1 | Gallery | elev 16, dist 40, fov 45 | dust kind 2, amount 0.30 |
  | 4 | `snow_postcard` Snow Postcard | `snow_spires` | natural | off | 3:2 | Clean | elev 14, dist 40, fov 45 | — |
  | 5 | `ocean_view` Ocean View | `clean_daylight` | natural | off | 16:9 | Clean | az 65, elev 9, dist 40, fov 45 | water reflection 1.45 |
  | 6 | `vertical_story` Vertical Story | `pastel_dream` | natural | off | 9:16 | Clean | elev 18, dist 28, fov 45 | DOF on, aperture 0.32, max blur 5, tilt 0.15, exposure ×0.86 |

- **Aspect chip** — cycles all six aspects (16:9 → 1:1 → 4:5 → 3:2 → 9:16 → 2.39:1), updating
  the live frame guide, aspect chip label/highlight and (when no explicit template was picked)
  the still template + default target size.
- **Render 4K** — renders the current view as an offscreen PNG still (see below), saves it to
  the output directory and shows a transient `Saved 3840×2160 PNG` toast in the status bar
  (~3 s, green; red error pill on failure). **F9** (world mode) does the same. **Quick / Studio**
  — clicking `Studio` enters Studio mode (active text1 medium); clicking `Quick` returns;
  `Ctrl+2` / `Ctrl+1` do the same from the keyboard. Both modes share the same `QuickState`, so
  switching loses nothing (see "Studio mode" below). **FX chip
  (`+ Effect` / `FX: …`)** — click cycles the finishing FX layer Off → Flare → Leak → Star →
  All → Off; on states raise the matching params to the chip floors and the chip shows active
  accent styling; a preset selection resets it to Off. **World chip / Logo / ⋯ / camera chip**
  — hover affordance only, no popovers yet (camera mode/hints are driven by keys `Tab`/`C`,
  not by clicking the chip). **Find a shot chip** — cycles shot candidates (see below).
- All chips lighten on hover (`hover` fill, text1); primary button hover is `accent_hover`;
  slider knob grows slightly on hover/drag.

### Find a shot (auto scout)

- **Scan:** during `load_region` (after the water/metal scan) `scan_shots_into` walks the loaded
  sections once: every block state is classified by `block_is_interesting` / `shot_block_weight`
  — natural terrain is excluded (stone, cobblestone, deepslate, tuff, diorite/granite/andesite,
  gravel, sand*, dirt*, grass*, snow*, ice*, leaves*, clay, water, ores `*_ore`, raw blocks,
  moss_block/mossy_cobblestone, plants/flowers/saplings/ferns, glow_lichen, bedrock, air …),
  while built blocks count as interesting: concrete + concrete_powder, glass/stained glass/pane,
  quartz (block/pillar/bricks/smooth/chiseled), planks + wooden building blocks (`*_log`,
  `*_wood`, stairs/slabs/fences/gates/doors/trapdoors/buttons/pressure plates/signs of the wood
  families), bricks (stone/mossy/cracked/chiseled/deepslate/nether/red nether/mud), deepslate
  tiles, lanterns, soul/sea lanterns, glowstone, end rod, shroomlight, froglights, candles,
  beacon, redstone lamp, copper + exposed/weathered/oxidized/waxed variants, prismarine (+
  dark/bricks), wool, terracotta + glazed, purpur, amethyst, bookshelf, crafting table, anvil,
  iron bars, obsidian, nether wart block. Glass-family and emissive blocks get weight 2 (score
  bonus), other interesting blocks weight 1.
- **Per-chunk stats:** count, weighted score, sum of block centers, and a 6-slot top-list of
  dominant block states. Candidates are the per-chunk cluster centers (`sum / count`), ranked by
  score (tie-break count, lower index) with horizontal non-maximum suppression: an already
  chosen candidate suppresses the next ones within `shot_suppress_radius(count, 24)` blocks in
  XZ (`24` base, `2*sqrt(count)` for big hubs/trees so a second candidate is not placed inside
  the same build). The top 16 ranked clusters are checked for camera clearance (the 3/4 orbit
  eye cell and 4 samples along the first 40 % of the eye→pivot sight line must be air in the
  loaded chunks) and up to 5 candidates are kept. Each candidate stores world center, count,
  dominant short block path, label `"<Pretty Block> · N blocks"` and source chunk. Load/reload
  log: `shots: N candidates (top: <name> x<count> at (x, y, z))` followed by one
  `shot i: <name> x<count> at (x, y, z) chunk (cx, cz)` line per remaining candidate.
- **Apply:** `QuickState.apply_shot` / `next_shot` (Find a shot chip click → first press
  candidate 1, later presses advance and wrap; `Ctrl+Shift+F` cycles too; Studio → World →
  Find a shot lists the candidates as buttons + `Next shot`; CLI `--shot N` applies after the
  startup load). Applying switches Fly/Iso to Orbit, moves the orbit pivot to the candidate's
  world center (Y clamped to `pivot_base_y ± 40`), frames it at azimuth 41.25°, elevation 30°,
  distance `24 + sqrt(count)` clamped 26–55 blocks, and shows the candidate label as a toast.
  Look, time, filter, FX and tweaks are never changed. The cache label becomes `Shot i/N ▾`
  (accent hairline). If the candidate is far from the region center the normal streaming reload
  fires around the new focus (camera stays put) and the candidate list refreshes for the new
  region with the current index clamped. Studio World shows the candidate list (up to 5 buttons
  with the active one highlighted) plus `Next shot`; with no candidates it shows
  `Shot candidates: none`.

## Home screen, world picker, recent worlds, live switching, System theme (M22)

PLAN §1.2 "the first 30 seconds" (launch → Open a world: folder picker, drag-drop, or recent),
§9.1 empty state, §8.2 app settings (Appearance System default, recent worlds, reopen last
world).

### Startup state machine

`choose_start_mode` (pure, tested) decides from `StartContext { has_world_arg, has_demo_arg,
home_flag, last_exists }`, the demo name and settings `last_world`:

| Priority | Condition | Mode |
|---|---|---|
| 1 | explicit `--world PATH` | world (CLI options honored as before: `--center`, `--fly`, `--camera`, `--shot`, `--mat`, …) |
| 2 | explicit `--demo mesh\|gradient` | demo (unchanged, no UI) |
| 3 | settings `last_world` non-empty, exists on disk, `--home` not passed, `--no-settings` not passed | world (reopen last world; CLI framing defaults) |
| 4 | otherwise | **home screen** |

With no arguments the app opens on home (previously the mesh demo). `--home` forces home even
with a usable `last_world` (`--world`/`--demo` still win); `--no-settings` has no `last_world`
or recents → home unless `--world`/`--demo`. A `last_world` whose folder was deleted falls
through to home (the stale entry stays in recents until clicked, which shows the inline error
and removes it).

### Home screen (empty state)

Drawn in a new `home_mode` loop branch: `App.draw(elapsed)` renders the first-light gradient
backdrop, a black 110-alpha scrim calms it, then `draw_home` adds one centered card (flat
`surface1`, 1 px hairline, radius 14, no shadow) with the UI batch — no world / GPU meshes
required (text atlas + gradient path only; works on home and in both themes):

- **Mark + title:** 32 px amber rounded tile with a `surface1` cut-out + amber core (the top-bar
  viewfinder-cube motif at 1.6×), `Voxel` 28 px semibold.
- **Copy:** `Open a Minecraft world to start` (15 px medium) + two-line hint `Reads your world
  folder and the assets from your own .minecraft —` / `nothing is uploaded or bundled.`
  (12 px text3).
- **Actions:** amber primary **Open folder…** (`primary_button`, hover `accent_hover`) + quiet
  **Try the demo scene** (`surface2` fill, hairline border, radius 8, hover `hover` + text1).
- **Inline error line:** danger dot + message under the buttons when a pick fails (`HomeState`
  keeps a pre-shortened `error_show`, no per-frame string building); cleared on the next
  successful load.
- **Recent worlds:** up to 5 rows from settings `recent_worlds` (settings stores up to 8): name
  (cached display label, folder leaf after restart) 13 px medium text1 + path 11 px text3
  (pre-shortened to 56 bytes) + right-aligned `Open →`; hover lifts fill to `hover` and border
  to `hairline_strong`. Clicking loads that world; a missing folder shows `World folder not
  found: <path>` inline, logs `error: world: World folder not found: ...`, removes the entry
  from recents (and clears `last_world` when it matched) and persists.
- **Footer:** hairline + `Assets: <jar>` (the client jar for the last world's version when
  readable, else the auto-detected `.minecraft` jar, else `not found — pass --jar`;
  pre-shortened to 52 bytes) left, `Voxel 0.1 · Blood` right.
- **Card metrics:** width 560 (clamped to `w - 32`), height 261 with no recents (`+48 + n·52 +
  (n−1)·6` for the recent block, `+28` for the error line), centered horizontally and vertically
  and clamped 12 px from the top on short windows. `home_layout` is shared by draw and
  hit-testing.
- **Input:** hover (`MouseMove`), left click on Open folder… / Try the demo scene / a recent
  row, **Enter** = open folder; Esc does nothing on home; the window close button / Alt+F4 quits
  (same as world mode). `--frames N`, `--headless` and `--theme` work on home.

**Transitions out of home** (between frames, before the next `frame_begin`): Open folder… →
`App.open_folder_dialog("Open a Minecraft world")` (native modal `IFileOpenDialog`, folder mode,
owner = app hwnd; `VOXEL_TEST_WORLD_PICK=<folder>` env hook returns a path without a dialog for
scripted tests) → `prepare_world` (validate: folder root, level.dat, jar, pack, tint lookup,
regions) → `commit_world` (region load, Orbit camera reset, clip off, suggestions/shots
recomputed, world chip label) → `world_mode = true`, `home_mode = false`; on failure the anvil
reason is shown inline and the app stays on home (stdout `error: world: ...`). Try the demo
scene → `init_mesh_demo` uploads the demo texture array + platform/props into the running
window (`tex_id`/`platform_id`/`props_id`) and switches to the existing mesh-demo draw path.
Drag & drop a folder anywhere on home (or in world mode) follows the same load path.

### World picker + live world switching

- **World chip (Quick & Studio top bar):** `q.world_label` now shows the loaded world's
  display name from level.dat, shortened to ~24 bytes on a UTF-8 code-point boundary via
  `brief_text` + ` ▾` (`world_chip_label`: e.g. `Skyfrost Tree - Floating… ▾`, `Christmas
  Island ▾`, `Open world ▾` when unknown); the chip width is measured from that label so
  `look_chip` and the rest of the top bar shift with it. The old hard-coded
  `"Christmas Island ▾"` is gone.
- **Click the world chip** (Quick or Studio) → `q.open_world_requested` → the app loop releases
  mouse capture, calls `App.open_folder_dialog("Open a Minecraft world")`, and on a pick runs
  the live load. Cancel does nothing.
- **Studio → World → Open world** section (new top section): amber primary **Open world…**
  (`CID_B_OPEN_WORLD`, same dialog/switch path), a `Recent worlds` info row (`N saved` /
  `none yet`) and up to 5 recent-world buttons (`CID_B_RECENT0..4`, labels from
  `q.recent_labels`); clicking a row sets `q.pending_world_path` and loads that world directly.
- **Live load flow** (`app.blood` loop, between frames):
  1. `prepare_world(path, "")` — resolves the world root, reads level.dat, auto-detects the
     client jar for the world version, reads + parses the jar into a `mcdata.Pack`, builds the
     tint lookup and lists the region files. **Nothing in the running app is touched**, so any
     validation error keeps the old world untouched and only prints `error: world: <reason>` +
     shows a status-bar toast `Could not open world`.
  2. `commit_world(...)` with `world_opts_fresh(radius)` — resets per-world editor state
     (`camera_mode = Orbit`, `reset_camera()` default framing azimuth 0.72 / elev 38° /
     distance 40 / FOV 45 / iso 60 / fly speed, clears held keys, camera path cleared, clip
     reset to off + re-centered on the pivot, `ui_hidden = false`), keeps **material rules**
     (`q.mat_rules` is handed to `load_region`, resolved rules adopted back) and all app
     settings (look, filter, FX, aspect, template, theme, recents), sets pivot to the new
     player/spawn, loads the region (reusing `rs`: old GPU meshes + texture array destroyed,
     registry/set/table/rules/overlays/tints repacked for the new jar, buffers reused),
     refreshes `q.home_spawn`/`home_player`/`has_player`, installs the new Materials inventory,
     shots + world-mood suggestion, and updates the world chip label.
  3. On success: loop locals (`world_dir`, `region_dir`, `world_name`, `world_title`,
     `world_jar`, `pack`, `tint_lookup`, `regions`, `world_pivot`, `region_cx/cz`,
     `region_anchor_y`) are swapped, stdout prints `world switched: <old> -> <new> (N ms)` (home
     picks print `home: opening world <name> (N ms)`) followed by the normal full load report
     (`world: ...`, `jar: ...`, `pivot: ...`, …), loop timing resets, `studio_info` refreshes,
     a toast `Opened <name>` shows, and `q.record_recent(world_dir, world_name)` updates
     `last_world` + `recent_worlds` and bumps `settings_rev` (persisted to settings.json).
  4. If `load_region` itself fails (e.g. texture upload OOM after the old meshes were already
     released): stdout `error: world: <reason>`, toast shown, the **previous world is
     re-prepared and committed** to roll back; if that also fails the app reports
     `world reload failed` and exits 3.
- **Drag & drop:** the Win32 window calls `DragAcceptFiles(hwnd, TRUE)`; `WM_DROPFILES` stores
  the first dropped path (UTF-8, 1024-byte buffer) and `vx_take_dropped_path` is polled once
  per frame (`App.take_dropped_path()` → `Option<str>`, allocation-free when nothing was
  dropped). A drop triggers the same load path in world mode (switch) and on home (pick); a
  dropped file is reported as not-a-world inline/toast.
- **Memory:** 3 live switches via the world chip (CardyCraft → Skyfrost Tree ×3):
  private bytes 416.2 → 380.9 → 390.6 → 388.7 → 381.8 MB settled (bounded; the lighter
  Skyfrost world replaces the heavier CardyCraft region). Old meshes/texture array are
  destroyed by `reset_region_runtime` inside `load_region`; no mesh/texarray handles leak.

### Recent worlds + settings

- `AppSettings` adds `last_world: str = ""` and `recent_worlds: Vec<str> = []` (JSON:
  `"last_world"`, `"recent_worlds"`). Old settings files without the keys decode to none/empty;
  wrong-typed values fall back to defaults. Normalization trims trailing `\`/`/` (keeping roots
  like `C:\`), dedupes recent entries case-insensitively (`/` ≡ `\`), drops empties and caps at
  `RECENT_WORLDS_MAX = 8`.
- `QuickState` holds `recent_worlds`, `recent_labels` (name, ≤ 30 bytes / leaf fallback),
  `recent_short` (path, ≤ 56 bytes), `last_world`, `world_label`, `open_world_requested`,
  `pending_world_path`, `system_light`; `to_settings()` snapshots the two new fields.
  `set_recents` fills from settings at startup; `record_recent(path, name)` moves the world to
  the front (dedupe, cap 8, keeps cached labels of other rows), sets `last_world` and bumps
  `settings_rev`; `remove_recent(idx)` drops a row and clears `last_world` when it matched. Both
  are called for every successful load (CLI `--world`, reopened `last_world`, home pick, world
  chip, Studio Open world, Studio recent row, drop).

### System theme

- `gpu.system_light_theme() -> i32` (Win32 `RegGetValueW` on
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme`:
  1 light / 0 dark / -1 missing-error) is read once at startup into `q.system_light` and
  refreshed at the 2×/s title cadence while appearance is `system` (live OS theme changes do
  not need a restart).
- `resolve_theme_name(appearance, system_light)`: explicit `dark`/`light` override; `system` +
  1 → Light palette, `system` + 0/-1 → Dark palette. Used by the world UI (Quick + Studio) and
  the home card. `--theme dark|light` stays an explicit override for the run; config/
  `settings.json` `theme` is `system|dark|light`.
- Studio → Settings → `Resolved theme` (`appearance_summary(q.appearance, q.system_light)`)
  shows `Light (System)` / `Dark (System)` for System and `Light` / `Dark` for explicit picks.
  `Reset all settings` keeps recents/last_world.

### Verification (M22)

- **Tests:** 216 workspace tests green (+7 new in `app_tests.blood`: 10 new asserts groups —
  theme resolve with system flag + Studio resolved-theme row, recent worlds add/dedupe/cap/
  order/path compare, settings round-trip + old-file defaults + QuickState record/remove/cap,
  world chip label UTF-8 truncation, startup precedence matrix, home layout geometry + event
  routing + inline anvil error labels, Studio World tab rows/click routing). Updated the
  existing `theme resolve` test to the new `(appearance, system_light)` signature
  (system+0 → dark preserved). `blood check gpu app` ok, `blood lint gpu app` 0 findings,
  `blood build app.main -o target\voxel.exe` ok.
- **Smoke:** `--no-settings --home --frames 10 --headless` exit 0 (10 frames, summary `home
  screen, gradient backdrop + UI card`); `--demo mesh --frames 10 --no-settings` exit 0;
  `--frames 10 --world CardyCraft --no-settings --w 640 --h 360 --headless` exit 0.
- **D3D12 debug layer (`VX_D3D12_DEBUG=1 VX_LOG=1`):** home 20 frames — `0 stored messages, 0
  errors, 0 warnings`; CardyCraft and Skyfrost 20 frames — `0 errors, 20 warnings` (all the
  pre-existing `ClearRenderTargetView` "no clear value at resource creation" warnings).
- **Memory (private bytes):** home idle 20 s flat **255.8 MB** (spread 0.0 MB); CardyCraft
  world idle 20 s flat **413.0 MB** (spread 0.0 MB); 3 live chip switches **416.2 → 380.9 →
  390.6 → 388.7 → 381.8 MB** settled. `target\m22-mem-test.ps1` / `m22-mem-test.out`.
- **Scripted UI (`target\m22-ui-test.ps1`, 1264×721 client after `MoveWindow 1280×760`, env
  `VOXEL_TEST_WORLD_PICK`, `target\m22-ui-test.out`):**
  - (a1) `--no-settings --home` + pick `C:\Windows`: click Open folder… → `error: world: not a
    Minecraft world (no level.dat found) (C:\Windows)`, app alive on home, inline error shown,
    WM_CLOSE exit 0.
  - (a2) `--no-settings --home` + pick Skyfrost Tree: click Open folder… → stdout `home:
    opening world Skyfrost Tree - Floating Island Winter Server Spawn (417 ms)` + full `world:`
    report, alive, F9 saved 3840×2160 still (`still saved: ...`), WM_CLOSE exit 0.
  - (b) `--world CardyCraft --no-settings` + pick Skyfrost Tree: click world chip (client
    130,24) → `world switched: Christmas Island -> Skyfrost Tree - Floating Island Winter
    Server Spawn (464 ms)` + `world: ...` + new jar `1.21.11`, alive, `still saved:` after F9,
    WM_CLOSE exit 0; chip reads `Skyfrost Tree - Floating… ▾`; private bytes flat across the
    switch (419–421 MB).
  - (c) temp `LOCALAPPDATA` (no `--no-settings`): load CardyCraft, chip-switch to Skyfrost,
    close → `settings.json` has `last_world = ...\skyfrost-tree--53072`, `recent_worlds` =
    [skyfrost, resolved CardyCraft root]; relaunch with no args → `opened ..., world mode` +
    `world: Skyfrost Tree...`; relaunch `--home` → `opened ..., home` (no world load);
    hand-edited `last_world`/recent pointing to a missing folder → home (last_world missing);
    click the recent row → `error: world: World folder not found: C:\m22-no-such-world`,
    inline error, row removed, `last_world` cleared in settings.json, exit 0.
  - (d) `--studio` (World tab clicked at client 24,79): click a Studio recent row → `world
    switched: Christmas Island -> Skyfrost Tree ... (442 ms)`, exit 0.
  - (e) `--no-settings --home --frames 10 --headless` exit 0.
  - Also checked: home **Try the demo scene** click → `uploaded 4 texture layers ...` demo mesh
    summary, exit 0; the real `IFileOpenDialog` opened titled "Open a Minecraft world" with
    folder mode ("Select Folder") when the test hook env var was unset (observed during a failed
    click test), owner = the Voxel window.
- **Captures (`captures\`):** `m22-home.png` (home, dark, no recents: centered card, mark +
  Voxel, subtitle/hint, amber Open folder…, quiet Try the demo scene, assets + version footer),
  `m22-home-light.png` (`--theme light`), `m22-home-error.png` (invalid pick → inline danger
  line, stays on home), `m22-home-recents.png` (3 recents: name + dim path + Open →, error-free;
  later copy shows `m22-no-such-world` row), `m22-home-missing.png` (missing recent clicked:
  inline error + row removed), `m22-after-load.png` (world loaded from the home card, Quick UI
  with real chip), `m22-ui-chip.png` / `m22-switch.png` (Quick UI over Skyfrost Tree after the
  chip click: chip `Skyfrost Tree - Floating… ▾`, look chip, suggested chip, dock),
  `m22-reopen-last.png` (relaunch with no args reopening last_world), `m22-ui-world-tab.png`
  (Studio World tab: `Open world` section, amber `Open world…`, `Recent worlds 2 saved`, two
  recent rows, then World info).

### Known gaps / notes (M22)

- Drag & drop is implemented natively (`DragAcceptFiles` + `WM_DROPFILES` →
  `vx_take_dropped_path`, polled every frame on home and in world mode) but is not covered by a
  scripted test (a cross-process `WM_DROPFILES` needs a real shell `HDROP`; only the native
  polling path is compile-checked).
- Recent display names are not persisted: after a restart the home card and Studio rows show
  the folder leaf until the world is loaded once (which records the level.dat name again).
- No recent-world thumbnails, no per-world settings/last camera/look (all app settings are
  global; only the world root is remembered), no "remove from recents" button besides clicking
  a missing folder, no "Close world" back to home (relaunch or `--home`).
- Live switches are synchronous (a ~0.4–0.5 s hitch at radius 4 while the region loads); the
  picker is a blocking modal dialog on the UI thread (frame loop pauses while open).
- Studio World recent rows show up to 5 of the 8 stored entries (home also 5); no paging.
- The world chip truncation is byte-based (~24 bytes) rather than pixel-measured.
- The home footer's `Assets:` jar is resolved once at startup (version of `last_world` when
  readable else newest `.minecraft` jar); it is not re-detected after a pick without restart
  (the world load itself always resolves the right jar).
- The Windows theme is polled at the 2×/s title cadence while appearance is `system` (no
  `WM_SETTINGCHANGE` listener).

## Studio mode

Studio mode (`Quick | Studio` toggle in the top bar, `Ctrl+2` / `Ctrl+1`, or `--studio`) is a
view over the same `QuickState` as Quick mode: the world keeps rendering full-window behind the
shell, and every Quick chip/slider/keystroke keeps working (Camera modes, Home, `[`/`]`, `H`,
F9, wheel zoom over the viewport, RMB orbit/pan). Stills and `--frames` work unchanged.

### Shell & layout

- **Top bar (48 px) / status bar (28 px):** identical rects to Quick mode (`QuickLayout.compute`
  returns the same top-bar rects plus `studio`, `rail`, `panel`, `panel_view`), so nothing jumps
  when switching. The frame guide is skipped in Studio mode (Quick mode unchanged).
- **Left icon rail (48 px, surface0):** 8 tabs — `W` World, `L` Look, `C` Camera, `F` Finishing,
  `O` Overlay, `R` Render, `S` Settings, `M` Materials — each a 40×46 item (20 px rounded letter tile + 8 px
  label); active tab = `selected` fill + 2 px amber bar on the left edge + amber tile + text1
  label; hover = `hover` fill. Clicking selects the tab and resets the scroll.
- **Panel (`x = 48..368`, 320 px, surface1, 1 px hairlines on both vertical edges, 40 px tab
  header + hairline):** opaque themed surface; compact rows 30 px (sliders/cycles/toggles),
  26 px info rows, 42 px two-line info rows for paths/titles, 34 px collapsible section headers,
  28/36 px buttons. Panel padding 12 px → 296 px content column. The canvas camera HUD chip moves
  right of the panel (`x = 380`) in Studio mode.
- **Row list + clipping:** `studio_build_rows` walks the active tab with a cursor and returns a
  fixed-size stack array `StudioRows` (up to 96 `StudioRow { kind, id, arg, rect, vis }`,
  allocation-free). Row rects already include the scroll offset; `vis` is true only when the
  whole row lies inside the scroll viewport, and both drawing and hit-testing skip `!vis` rows —
  so click/drag rects always match what is on screen. Rows are never emitted for collapsed
  sections. A slim 3 px scrollbar thumb (`track` track, `text3` thumb, min 28 px) is drawn on
  the panel's right edge whenever content overflows the viewport.
- **Scrolling:** wheel over the rail/panel scrolls the panel by `delta/120 × 42 px`, clamped to
  `0..max_scroll` (`studio_wheel_scroll`/`studio_scroll_clamped`); the camera is not zoomed. The
  scroll offset is clamped in `draw_studio` if the content shrinks (e.g. collapsing a section).
- **Mouse semantics:** Studio panel/rail consume left clicks before the Quick dock (the dock is
  not drawn in Studio); slider drags (`studio_drag_id` + stored track rect) continue while the
  pointer moves anywhere and never start a camera orbit; RMB/MMB over the rail/panel is ignored
  while RMB/MMB over the viewport still orbits/pans/looks. `Esc`/focus loss clear drags/capture.
- **Sliders:** label left, 138 px track in the middle (accent fill, knob ring grows when
  hovered/dragged), right-aligned value text (font 12/11.5 px Geist). Click jumps to the value
  under the cursor; drag updates live; **double-click** (same slider within 350 ms) resets it to
  the preset/default value. Formatted value strings are slot-cached in `QuickState.fmt_key`/
  `fmt_txt` (rebuilt only when the rounded value changes); idle frames build no strings (the
  read-only `StudioInfo` strings are rebuilt only on state/focus change).
- **Cycles:** value chip with `‹` / `›` arrow zones (click the left 22 px zone = previous, rest
  = next), accent hairline when non-default. **Toggles:** On/Off text + pill switch (amber track
  when on). **Buttons:** quiet (surface2 fill + hairline; hover `hover`, press `selected`, active
  = accent hairline + text1 medium; 180 ms press flash) and amber primary (Render still).
- **Shadow/vertex budget:** Studio widgets use rectangular fills + 1 px outline hairlines and
  10-segment knobs to stay inside the shim's 16,384-vertex UI batch per frame; `gpu.App.ui_draw`
  now copies up to `UI_MAX_VERTICES` (16,384, the native `VX_MAX_UI_VERTICES`) instead of
  clamping at 4,096 (a panel full of sliders exceeded 4,096).

### Tabs & controls

- **World:** collapsible World info (read-only, refreshed at most 2×/s when the focus moves or
  after a load/reload/still): World `name · version`, Region center, Radius, Chunks `loaded ·
  meshed`, Quads, Vertices, Translucent `quads · meshes`, Light candidates, Metal blocks, Water
  `level Y`/none, Camera position; Actions: `Reload region` (forces a synchronous re-center
  reload at the current focus chunk, even inside the streaming threshold), `Back to player`,
  `Back to spawn`; `Find a shot` (candidate buttons `"<Block> · N blocks"` with active
  highlight, plus `Next shot`; `Shot candidates: none` when the scan found nothing).
- **Look:** sections `Preset` (grid of the 8 look rigs using `set_look`; active = accent
  hairline), `Recipes` (2-column grid of the 7 recipe bundles using `apply_recipe`; active
  highlight while the recipe's look + aspect are in effect), `Essentials` (Light time slider 0..24 h, Filter cycle, Exposure `0.25..1.5 × rig
  exposure`, Bloom `0..1.2`, Cloud cover `0..1`, Particles kind cycle None/Snow/Dust/Embers,
  Particle amount `0..1`, Water wave `0..1.5`, God rays `0..1`, FX layer cycle), `Advanced`
  (collapsed by default: Saturation `0.5..1.5`, Contrast `0.6..1.5`, Warmth `−0.3..0.3`,
  Vignette `0..0.8`, Grain `0..0.5`, Cloud altitude `80..200 b`, Cloud thickness `20..120 b`,
  Mist density `0..1.2`, Emissive gain `0.4..1.8`, Leaf translucency `0..1.2`, Water reflection
  `0..1.5`, Caustics `0..1.2`, Foam `0..1`, Micro-PBR `0..1.2`, Depth of field toggle, DOF
  aperture `0..1.5`, Tilt-shift `0..1`, Lens flare / Light leak / Star filter `0..1.2`), and
  `Reset overrides` (accent hairline while any override is active).
- **Camera:** section `Camera` — Orbit / Fly / Iso buttons (`set_camera_mode`, state-preserving),
  Field of view `25..80°` (applies to live `fov_y` and stills; default 45), Elevation `−5..85°`
  and Azimuth `−180..180°` (Orbit/Iso; drives the orbit camera), Iso size `20..200 b` (Iso),
  Fly speed `2..120 b/s` + Fly yaw `-180..180°` + Fly pitch `-89..89°` (Fly). Section `Camera
  path & animation` (M18) - `Keys` info (`3 keys`), `Add key here` | `Remove last`, `Clear path`
  | `Play / Pause`, `Easing` cycle (Smooth / Linear), `Duration` `2..120 s` (whole seconds),
  `Playhead` `0..duration` (scrubbing pauses and turns Preview on), `Preview path` toggle, `FPS`
  cycle (12 / 24 / 30 / 60), `Render animation` primary button, `Output` (frames folder) and
  `Last animation` (`anim-….mp4 (36f @ 12 fps)`) two-line info rows. Section `Clip
  region` (M17) - `Clip region` toggle, `Shape` cycle (Cylinder/Box), `Radius` `8..120 b`
  (cylinder) or `Half width` + `Half depth` `8..120 b` (box), `Bottom offset` `-80..0 b`, `Top
  offset` `0..120 b`, `Center on pivot` button and a `Clip` info row (`Off` or e.g. `cylinder
  r=24 center=(499.3,899.8) y=[54..98]`); values apply to the world on drag end (mouse up) /
  toggle / cycle clicks, the info label refreshes then (pending value visible on the knob while
  dragging), new rows live at rows inside the Camera tab. Section `Depth of
  field` - DOF toggle, Focus distance `1..200 b` (shown while DOF is on; overrides the mode's
  default focus distance, `camera_focus_dist`), DOF aperture, Max blur `0..24 px`, Tilt-shift.
  Section `Navigation` — `Home: spawn`, `Home: player`, `Reset camera` (azimuth 0.72 rad,
  elevation 38°, distance 40, iso 60, fly speed 20, FOV 45, fly pose re-derived from the pivot).
- **Finishing:** Top section **Finishing stack** (M26) - nine compact rows in fixed pipeline
  order with a summary and an On/Off toggle (or `Clear` for FX emitters) where a control
  exists: Camera filter (`Natural`), Effect card (`None` / card name, toggle off resets the
  card), LUT (`None` / file name, toggle off), Split toning / detail (`Off` / `Split` /
  `Detail` / `Split + Detail`), Lens dirt (value, toggle off -> 0), Overlay image (file name /
  `None` / `Off`, toggle on/off), FX layer (`Off` / `Flare` / `Leak` / `Star` / `All`, toggle
  off), FX emitters (`N emitters`, `Clear`), Particles (`None` / `Snow` / `Dust` / `Embers`).
  Section Effect card (cycle, Strength/Param sliders, hint, outline, active summary, Reload
  custom cards, Custom cards info), LUT (cycle, strength, Reload LUTs, LUT files), FX emitters
  (info, add grid, list with select/x, Place in viewport, Preset/Colour cycles, sliders, Clear
  emitters), Split toning & detail (shadow/highlight tints, balance, strength, sharpen,
  clarity), Lens dirt (slider 0..1.2), Overlay image (info `loaded WxH` / `none`, `Load
  image...` / `Clear` buttons, Opacity slider 0..1, Blend cycle Normal / Screen / Add /
  Multiply / Overlay / Soft Light, Fit cycle Fit / Fill / Stretch), Camera filter & FX (Filter
  cycle, FX layer cycle, `Off / Flare / Leak / Star / All` preset buttons, Lens flare / Light
  leak / Star filter sliders 0..1.2), and a read-only `Active effects` list computed from the
  effective rig (camera filter, FX layer, god rays, lens flare, light leak, star filter,
  particles `kind · amount`, film grain, vignette).
- **Overlay:** Frame — Aspect cycle (all six: 16:9 → 1:1 → 4:5 → 3:2 → 9:16 → 2.39:1, `‹` goes
  back; label shows `16:9` / `1:1` / `4:5` / `3:2` / `9:16` / `2.39:1`, active hairline when
  non-16:9), Template cycle (Clean / Gallery / Cinema; cycling marks an explicit template pick);
  Branding (M26) - inline **Credits** and **Mark** text fields (click to focus: accent border,
  selected fill and a caret after the text; type via `Event.Char`, Backspace deletes the last
  code point, Enter / Esc / a click elsewhere blurs; keyboard shortcuts are suppressed while a
  field is focused; default `credits` / `logo` placeholders, cached truncated display strings,
  96-byte budget), `Load logo...` (native file picker filtered to `*.png;*.jpg;*.jpeg;*.webp;*.bmp`,
  `VOXEL_TEST_FILE_PICK` hook) / `Clear logo` buttons, Logo info (`loaded WxH` / `none`), Logo
  size 0.5..2.0x, Logo opacity 0.1..1.0, Credits size 0.6..1.6x, Credits opacity 0.3..1.0
  sliders (double-click reset), Placeholders info (`credits · logo`). The Quick-mode frame
  guide (non-16:9 aspects) now shows the real credits / mark text (truncated) and dims the
  `logo` placeholder when a logo is loaded; stills draw the logo image itself.
- **Render:** Output size — 8 preset buttons (`1920×1080`, `2560×1440`, `3840×2160`,
  `1024×1024`, `2048×2048`, `4096×4096`, `7680×4320`, `2160×3840` vertical; click sets
  `still_w`/`still_h`, active highlight matches the effective target incl. the aspect default),
  Target row (effective `W × H`, all aspect defaults incl. `2160 × 2700`, `3240 × 2160`,
  `3840 × 1608`); Presentation — Template cycle, Aspect cycle, **Format** cycle
  (PNG → JPG → WebP; `‹` steps back), **Samples** cycle (1 / 4 / 8 / 16 accumulation
  sub-frames), **Transparent bg** toggle (alpha matte for stills; the live preview shows the
  backdrop as black/clear while on), **Renderer** cycle (Raster <-> Path traced (DXR)), **DXR
  path tracing** info row (`DXR tier 1.2` / `unavailable`), and while PathTrace is selected
  **PT samples** cycle (8 / 16 / 32 / 64) + **PT bounces** cycle (1 / 2 / 3), Output folder (wide); Save — amber `Render still` primary
  button (same request path as Render 4K / F9, uses the chosen size / template / aspect /
  format / samples / transparent / folder), `Render batch` button (one-recipe-per-frame queue:
  applies each of the 7 recipes in turn, renders at a 1280-long-edge preview of the recipe's
  own aspect into the output folder as `<n>-<recipe-id>.<ext>`, toasts `Rendered n/7` and
  `Batch: 7 saved`, then restores the pre-batch look/filter/FX/aspect/camera/FOV/template),
  `Copy last still` button (highlighted while PNG bytes of the last in-app still are kept;
  sends them to the clipboard as the registered "PNG" format; needs the last still to be PNG),
  `Open folder` button (opens/creates the effective output folder in Explorer via
  ShellExecuteW), Last saved (wide; file name of the last in-app still, set after a save; also
  printed to stdout and shown in the status-bar toast).
- **Settings:** Appearance `System / Dark / Light` buttons (instant; since M22 `System` follows
  the Windows `AppsUseLightTheme` flag: 1 → light, 0/-1 → dark, live-refreshed at the title
  cadence; previously System always resolved to dark
  today — the std library exposes no Windows registry API for `AppsUseLightTheme`, so the OS
  setting is not read yet), Resolved theme row (`Dark (System)` / `Dark` / `Light`), Application
  (Renderer = short adapter, Quality `High (auto)`, Accent `Amber #E6A23C`), Data (Data folder
  `%LOCALAPPDATA%\Voxel` wide, Settings file wide or `disabled (--no-settings)`), and
  `Reset all settings` (System theme, Golden Hour look → clears tweaks/filter/FX/time, 16:9,
  template follows aspect, default still size, default output folder; Studio mode and the active
  tab stay).
- **Materials (M15, tab `M`):** Block states list (8 per page, `‹ Prev` / `Next ›`, page label
  `1/13 · 99 states`, `Pick block`) → Override editor (Editing row, Class cycle Auto/Water/Glass/
  Ice/Emissive/Metal/Foliage/Snow/Stone, Texture cycle Auto + every valid texture-bank layer,
  Tint R/G/B sliders 0.2..2.0×, Makes emissive toggle, Light intensity 0.25..8×, Light radius
  0..32 b, Light colour cycle Auto/Warm/Cool white/Cyan/Orange/Red/Violet) → Scope (2×2 buttons
  World / Single / Connected / Box, scope summary + pick hint rows) → Rules list (per-rule row:
  summary left, `On`/`Off` toggle zone, `×` delete zone, click = select for editing; up to 10
  rows shown, `1/2 rules enabled` info, `Clear all rules`). Every control edits the selected
  state's rule live; the first change creates one (exact state name, current scope). See
  "Material overrides (M15)".

### Live overrides (`LookTweaks`)

- `QuickState.tweaks` holds 28 fields (all `has_* = false` by default) with `apply_tweaks(rig, t)`
  applied in `current_rig()` **after** `time_in_rig` and **before** `apply_filter` and
  `apply_fx`: `exposure` is a multiplier on the rig exposure; the other look fields are absolute
  overrides (bloom, saturation, contrast, warmth, vignette, grain, cloud cover/altitude/thickness,
  particle kind/amount, mist density, godray, emissive, leaf, water wave/reflection, caustics,
  foam, micro-PBR, DOF on/aperture/max blur/focus, tilt-shift, lens flare/leak/star) clamped to
  the slider ranges. With no flag set the rig is returned unchanged (presets never drift).
- Slider rows show the active override, or the preset rig's clamped effective value when not
  overridden (so the panel always reflects the current look). Selecting a look preset, pressing
  `Reset overrides`, or double-clicking a slider clears its override(s); the Light slider
  (`time_in_rig`) preserves tweaks because they are applied afterwards. Particle-kind overrides on
  a zero-particle rig (e.g. Diorama White) lift the amount to 0.45 so the change is visible.
- Camera FOV lives on `QuickState.fov_deg` (default 45) and is passed to both live and still
  view-projections (`camera_view_proj_fov` / `camera_still_view_proj_fov`); DOF focus override
  lives in `tweaks.dof_focus` and is read through `QuickState.focus_dist()` (used by the live
  loop and `render_current_still`).

### Settings persistence (`%LOCALAPPDATA%\Voxel\settings.json`)

- On startup (unless `--no-settings`) the app reads `%LOCALAPPDATA%\Voxel\settings.json` via
  `std.json` (`AppSettings`); missing files, missing keys and corrupt/wrong-typed documents fall
  back to defaults, and every field is normalized after decoding (unknown theme/look/filter/
  aspect/template values → defaults, FX layer wraps 0..4, half-set or out-of-range still size →
  0/0). Precedence: **CLI flag > loaded settings > built-in default**.
- Persisted fields: `theme` (`system|dark|light`), `studio_on`, `look` (preset id), `filter`
  (filter id), `fx_layer` (0..4), `aspect` (`16:9|1:1|4:5|3:2|9:16|2.39:1`), `template` (`clean|gallery|cinema`, `""`
  = follow aspect), `still_w`/`still_h` (0 = aspect default), `out_dir` (override; `--out` takes
  precedence and the effective folder is written), `samples` (1..32, clamped), `format`
  (`png|jpg|webp`, unknown → `png`), `quality` (1..100, out of range → 92), `transparent`
  (bool), `renderer` (`raster|pathtrace`, unknown -> `raster`), `pt_samples` (1..512, clamped),
  `pt_bounces` (1..4, clamped), `pt_denoise` (bool, default true), `clip_enabled` (default false), `clip_shape`
  (`cylinder|box`, unknown -> cylinder), `clip_radius` (1..512, out of range -> 26),
  `clip_half_w` / `clip_half_d` (1..512, -> 28 / 22), `clip_bottom_off` / `clip_top_off`
  (−200..200, inverted -> −14 / 34; default −14 / 34), `last_world` (world root of the most
  recent successful load; `""` = none; trailing separators trimmed; existence checked at
  startup, a deleted folder simply falls through to home), `recent_worlds` (world roots most
  recent first, trimmed, deduped case-insensitively with `/` ≡ `\`, capped at 8). Live slider
  tweaks, time-of-day, clip center, last-saved path and recent display names are not persisted
  (the clip re-centers on the pivot at start; recent labels fall back to the folder leaf).
  CLI precedence: `--format` > `--render` extension > settings > `png`; `--samples` /
  `--quality` / `--transparent` / `--renderer` / `--pt-samples` / `--pt-bounces` /
  `--pt-denoise` > settings > defaults (1 / 92 / false / raster / 32 / 2 / on).
- Saves happen on change (whenever a persisted control bumps `settings_rev`: Quick/Studio toggle,
  look/filter/FX/aspect/template/size/theme/reset, Ctrl+1/Ctrl+2, world load / live switch /
  recent removal) and on exit; the folder is created on demand. `--no-settings` disables both
  load and save. `Reset all settings` writes defaults (except Studio mode and the recent-world
  history, which are kept) immediately.
- **Appearance → System** (M22): `Resolved theme` in Studio → Settings shows
  `Light (System)` / `Dark (System)` when appearance is System (from the QuickState
  `system_light` flag) and `Light` / `Dark` for explicit picks; `--theme` stays an explicit
  override for the run.

## Stills: Render 4K, F9 and CLI `--render`

One still is **one complete frame rendered offscreen** (`gpu.App.still_render` →
`vx_still_render`) at the target size with the same pass chain as the live frame: shadow pass
(opaque + cutout meshes only, `light_view_proj` from the current rig) → HDR RGBA16F scene +
depth (sky + opaque meshes) → scene copy + read-only depth → translucent water/glass meshes
(the shim sorts them back-to-front by distance to the still camera) → 8-pass post chain
(bright + bloom 1/2 + 1/4, screen-space god rays at quarter res, composite with ACES/grade/
grain onto an sRGB target) → overlay-only UI batch + optional logo image → readback to tight
RGBA8 (top-to-bottom) → `pkg/image` PNG encode → file write. The still reuses the pending local
light list last uploaded by the live loop (same orbit camera, so the same nearest-64 lights)
and the current rig's `emissive_gain` / `leaf_translucency` / `godray_*` values.

- **What is in the frame:** world + post + **frame composition only** (dim strips, gallery
  hairline, letterbox bars, credits text, placeholder mark text, logo image). Editor chrome
  (top bar, chips, dock, status bar) is never part of the still overlay.
- **Camera / look:** same orbit camera (`azimuth`, `elevation_deg`, `distance`), look/time rig
  and animation clock as the live frame; only `view_proj` is recomputed for the target aspect
  with the **vertical FOV kept** (`still_view_proj`: same `mat4_look_at`, `mat4_perspective`
  with `aspect = W/H`), so a 1:1 still is the centered horizontal crop of the 16:9 view (same
  vertical extent as the preview's square guide, same center column). The same formula works
  for every aspect/size: 4:5, 3:2, 9:16 and 2.39:1 stills keep the live camera's vertical FOV
  (horizontal extent follows W/H), matching the live frame guide geometry for that aspect.
- **Target size:** `--size WxH` when given, else the aspect default: 16:9 → 3840×2160, 1:1 →
  2048×2048, 4:5 → 2160×2700, 3:2 → 3240×2160, 9:16 → 2160×3840, 2.39:1 → 3840×1608 (the aspect
  follows the current chip / `--aspect` / recipe).
- **Templates** (`app/still.blood`): `clean` (16:9, 4:5, 3:2, 9:16 default) = full-bleed output,
  no dim/border, credits/logo only when provided; `gallery` (1:1 default) = full-frame card at
  any aspect: hairline border inset 3 % of each side (2 px × H/760, white ~38 % alpha; for a
  square output identical to 3 % of the side), credits bottom-left and logo/mark bottom-right
  inside the border (placeholders `credits`/`logo` when omitted), no dim strips / no square
  crop; `cinema` (2.39:1 default) = 2.39:1 content band: outputs already ~2.39:1 (incl. the
  native 3840×1608 target, within 1 %) are full-bleed with no bars, narrower outputs (16:9,
  4:5, 9:16) get black letterbox bars top + bottom, wider outputs get pillarbox bars left +
  right; credits left and logo right on the bottom bar (or bottom safe area when there are no
  bars). All sizes (credits `15 × H/760`, logo box `62 × H/760` in gallery / `52 × H/760` clean,
  border thickness, margins) scale from the 760 px live reference; credits and marks get a soft
  drop shadow so they stay readable over snow/sky.
- **Logo image:** `--logo path` is decoded with `pkg/image` (`load_logo`), Lanczos-resampled
  down to ≤ 512 px on the long edge if larger, and passed to the shim as straight RGBA8. The
  shim uploads it into a temporary `R8G8B8A8_UNORM_SRGB` texture (SRV slot 73) and draws the
  overlay batch's logo quads with the **same UI PSO** (the UI shader multiplies by the sampled
  RGB, which is white in the glyph/fill atlas, so ordinary UI draws are unchanged). With no
  logo image, `--mark "text"` (or the gallery placeholder `logo`) is drawn as text in the logo
  box instead.
- **Output naming:** in-app saves go to `--out DIR` or `%USERPROFILE%\Pictures\Voxel` as
  `voxel-<world>-<preset>-<YYYYMMDD-HHMMSS>.<ext>` where `<ext>` is `png` / `jpg` / `webp` from
  the selected format (slugs lowercased with `-` separators; `-2`, `-3`, … appended if a file
  with that name exists; `preset` is `custom` while a Light-slider time is active). The
  directory is created with `std.sys.Fs.make_dir_all`.
- **Output line / toast:** every save prints
  `still saved: <path> (WxH, samples N, N ms)` to stdout (the last N = render [+ accumulate] +
  encode + write wall time); in-app also shows `Saved <W>×<H> PNG|JPG|WebP` in the status bar
  for ~3 s (or a red `Still failed` / `Save failed` pill).
- **CLI render mode:** `voxel --world DIR --render out.png [--size WxH] [--aspect A] [--recipe ID]
  [--preset ID] [--filter ID] [--fx MODE] [--shot N] [--elev DEG] [--radius N] [--credits "..."]
  [--logo path.png] [--mark "..."] [--template ...] [--samples N] [--format F] [--quality Q]
  [--transparent] [--headless] [--clock S]` loads the world (window shown, or hidden with
  `--headless`), renders 3 warm-up frames, renders the still, writes `out.png` (or `.jpg` /
  `.webp`), prints `still saved: …`, prints the summary and exits 0. This is the automated
  verification path; `--frames N`, `--demo mesh`, `--demo gradient` are unchanged.

Verification captures (from the `CardyCraft_Winter_Wonderland` world, radius 4, 1280×720 live
window; all in `captures\`, gitignored):

- `captures\still-golden.png` — 1920×1080 clean full-frame Golden Hour still (world + post only,
  no overlay, no editor chrome).
- `captures\still-card-1x1.png` — 2048×2048 Blue Hour gallery card: square render, hairline
  border, credits `WINTER WONDERLAND | CHRISTMAS ISLAND` bottom-left, `voxel-icon-256.png` logo
  bottom-right, no dim (the whole output is the card), no editor chrome.
- `captures\still-4k.png` / `captures\still-golden-4k.png` — 3840×2160 Golden Hour full-frame
  4K still (identical files).
- `captures\still-cinema-odd.png` — 1921×1080 (non-multiple-of-4 width) cinema template check:
  2.39:1 letterbox bars, credits + `VOXEL` mark on the bottom bar.
- `captures\still-diorama-card.png` — 2048×2048 Diorama White gallery card (`--preset
  diorama_white --elev 24 --filter natural`): studio-white backdrop, soft white mist cloud sea
  around the compound base, tilt-shift edges, hairline border, credits + logo.
- `captures\m6-diorama.png` — live UI (1280×760 outer / 1264×721 client) in Diorama White at
  elev 24: look chip `Diorama White ▾`, filter chip `Natural ▾`, build floating over the mist
  band on the white backdrop.
- `captures\m6-noir.png` — 1280×720 Noir still (`--preset noir --elev 16`): mono high
  contrast, grain, vignette, halation, subtle DOF + mist + overcast cloud deck.
- `captures\m6-pastel.png` — 1280×720 Pastel Dream still (`--preset pastel_dream --elev 14`):
  lavender/pink gradient backdrop, high-key low-contrast pastel grade, macro bokeh DOF.
- `captures\m6-snow-spires.png` — 1280×720 Snow Spires still: cool overcast daylight, bright
  cloud deck, low mist, cool grade.
- `captures\m6-clean-daylight.png` / `captures\m6-filter-tungsten.png` — 1280×720 Clean
  Daylight with Natural vs `--filter tungsten_800` (cool/greenish tint, halation, vignette).
- `captures\m6-pastel.png` etc. use the `--render` path; the still goes through the same DOF/
  tilt-shift/filter post chain as the live view.
- **Realism pass 4** (1280×720 stills unless noted; CardyCraft radius 4 reports
  `lights: 658 emissive blocks (glow_lichen x518, soul_lantern x101, end_rod x32, sea_lantern x7),
  64 uploaded (max 64)`):
  - `captures\m7-lights-night.png` — `--preset starry_night --elev 16`: night with glowing
    soul lanterns / sea lanterns / end rods / glow lichen and cool cyan pools on the snow and
    garden; the scene still reads as night.
  - `captures\m7-godrays-golden.png` — `--preset golden_hour --time 17.8 --azimuth 184 --elev 14`:
    low sunset sun visible between the two central spruces with soft god-ray shafts radiating
    over the arch/garden and snow; cyan local light pools in the garden.
  - `captures\m7-foliage-golden.png` — `--preset golden_hour --time 17.8 --azimuth 184 --elev 16`:
    same backlit framing; warm translucent spruce canopies and green backlit leaves on the near
    tree (vs black silhouettes without translucency).
  - `captures\m7-diorama-1x1.png` — `--preset diorama_white --aspect 1:1 --size 1024x1024`:
    studio white card, mist cloud sea, gallery border + credits/logo placeholders unchanged.
  - `captures\m7-lights-ui.png` — live window (1266×760 crop) in Starry Night at elev 16: Quick
    mode UI + glowing emissives + light pools (~177 fps on the RTX 3060).

### Realism pass 5: water depth, micro-PBR, metals, FXAA

- **Water** (`water.hlsl` + params `water_wave`, `water_reflection`, `caustics`, `foam`,
  `water_level`): screen-space reflections of trees/buildings/lanterns in ponds, animated
  caustics on submerged blocks (below the loaded region's highest water surface, printed at load
  as `water: N blocks, level Y ...`), shoreline foam rim, underwater tint when the camera is
  below the water level, calm/ocean moods per rig.
- **Surfaces** (`world.hlsl` + `micro_pbr`): derived relief normal + micro specular from
  neighboured texel luminance; metal family blocks (gold / iron / diamond / emerald / lapis /
  redstone / coal / netherite / raw blocks / copper + variants / quartz / prismarine / amethyst /
  beacon → `VERTEX_METAL` in `mesh/mesher.blood`, printed at load as `metal: N blocks (S states)`)
  get metallic F0 + sky env reflection.
- **FXAA** (`post.hlsl`): composite writes an LDR intermediate, `fxaa_ps` (3.11-lite, ~9 taps)
  writes the swapchain/still sRGB target before the UI overlay; `--fxaa on|off` (default on).
- Rig defaults (water_wave / water_reflection / caustics / foam / micro_pbr): golden_hour
  0.55/1.0/0.6/0.5/0.65, clean_daylight 0.8/1.0/0.8/0.5/0.6, blue_hour 0.5/1.15/0.3/0.4/0.55,
  starry_night 0.45/1.25/0.2/0.35/0.5, diorama_white 0.35/1.0/0.3/0.4/0.55, snow_spires
  0.4/1.0/0.3/0.4/0.65, pastel_dream 0.4/1.0/0.4/0.4/0.5, noir 0.5/1.1/0.2/0.3/0.6.
- Captures: `m8-water-day.png` (Clean Daylight 12:00, elev 16, foamy pond), `m8-water-golden.png`
  (Golden Hour 17:36, azimuth 184, god rays + pond + reflections), `m8-surfaces.png`,
  `m8-water-calm-night.png` (Starry Night elev 15, lights + calm water), `m8-fxaa-on.png` /
  `m8-fxaa-off.png` (A/B for edges).
- Per-frame allocations were removed from the interactive loop (text measuring/shaping via
  length-taking `vx_text_*_n` APIs, stack scratch arrays, hoisted `UiBatch`/sort/light buffers);
  memory is flat over long sessions and `Esc` clears drags/mouse capture instead of quitting.

### M9: camera modes + region streaming captures

- `captures\m9-fly.png` — live window (1296×759 outer / 1280×720 client) in **Fly** after
  pressing `C` and holding `W` for 1.2 s: HUD chip reads `Fly · WASD move · RMB look · Q/E
  up/down · 20 b/s`, camera has moved forward over the snow/trees, look chip `Golden Hour ▾`.
  (In the same run `]`/`[` flipped the look chip to `Custom ▾`, wheel/RMB-drag/Home/`H`/Esc
  were exercised without issue.)
- `captures\m9-iso.png` — same run, `C` again into **Iso**: chip `Iso · RMB orbit · wheel
  zoom`, orthographic isometric view of the compound and trees at 60-block ortho height.
- `captures\m9-recenter.png` — same run after flying 80+ blocks across several region reloads
  (radius 5, region center moved from chunk (31,56) to (22,52), then further in the memory
  run): chip `Fly · ...`, look chip `Custom ▾` (time stepped by `[`/`]`), different scenery at
  the new region — the whole world streamed in around the moving camera.
- `captures\m9-iso-still.png` — 1280×720 `--camera iso --render` still (ortho isometric, same
  post chain); `--render` also verified with `--camera fly --fly ...` and `--camera orbit`.
- Scripted interactive test (PowerShell + `PostMessage`, pattern in the slice report): radius 5
  CardyCraft run with `C` → Fly, `W` held 5.2 s (region reload logged), `F9` still saved
  (3840×2160, 277 ms), RMB look + Esc release + `WM_KILLFOCUS` clear, `WM_CLOSE` → exit 0;
  6384 frames in 35.5 s, avg 179.8 fps; 4 region loads at 524–746 ms.
- 1:1 `Diorama White` gallery card still (`captures\still-diorama-card.png` framing: `--preset
  diorama_white --elev 24 --filter natural --aspect 1:1 --size 2048x2048 --credits ... --logo
  ...`) re-rendered and inspected: composition, border, credits, logo and backdrop unchanged
  (only sub-1% per-pixel differences vs the existing capture, same framing/grade).

### Atmosphere pass: volumetric clouds + weather/atmosphere particles

- **Volumetric clouds** (`gpu/shaders/sky.hlsl`, `SceneParams.cloud_altitude` /
  `cloud_thickness` + existing `cloud_cover` / `cloud_speed`): the sky PS intersects the view
  ray with a cloud slab at world Y `[cloud_altitude, cloud_altitude + cloud_thickness]` and
  marches up to 20 jittered steps through 3D value-noise fbm density shaped by coverage and a
  rounded height profile. Wind drift scales with `time * cloud_speed`. Each sample is lit with
  3 sun-transmittance taps (Beer-Lambert) + powder + sky ambient (darker bases) + sun-side
  forward-scatter silver lining; night clouds use moonlit ambient/direct. Front-to-back
  transmittance; `cloud_cover <= 0.01` / `thickness <= 1` takes the fast path, backdrop
  overrides (Diorama White, Pastel Dream) skip the sky entirely. Captures show puffy sunlit
  Clean Daylight clouds with blue gaps, dense grey overcast in Snow Spires, and warm lit cloud
  wisps in Golden Hour.
- **Weather/atmosphere particles** (`gpu/shaders/post.hlsl` `particles_at` called from
  `composite_ps` after DOF and before exposure/ACES; `particle_kind` 0 none / 1 snow / 2 dust
  motes/sparkles / 3 embers, `particle_amount`, `particle_size`, `particle_speed`,
  `particle_bokeh`): procedural screen-space multi-layer hashed cells anchored to view yaw/pitch
  angles with camera-translation parallax, per-layer depth culling against scene depth `t3`,
  and no GPU particle buffers. Snow uses 4 falling/swaying flake layers + 2 coarse bokeh-disc
  layers (big soft bright-rimmed discs near the lens, slow fall, fade at cell wrap); dust motes
  drift on slow sines, twinkle, and brighten toward the sun (warm glow; on gradient/studio
  backdrops they become saturated pink sparkles + pink bokeh glows so they read on pastel
  white); embers rise with flicker in orange. Layers composite premultiplied-over and blend over
  the linear HDR scene before exposure/ACES. `--particles off` skips the branch; Diorama White
  has kind 0 / amount 0 (card unchanged, no clouds or particles).
- **Captures** (1280×720 `--render`, radius 5, CardyCraft):
  - `captures\m10-clouds-day.png` — `--preset clean_daylight --elev 8`: low camera, blue sky
    gaps between puffy sunlit volumetric clouds with shaded bases + depth.
  - `captures\m10-snow-spires.png` — `--preset snow_spires --elev 14`: dense overcast cloud
    slab, falling snow dots + big soft bokeh discs, readable compound.
  - `captures\m10-golden-dust.png` — `--preset golden_hour --time 17.8 --azimuth 184 --elev 14`:
    sunset god rays + warm glowing dust specks / soft halos, warm cloud wisps.
  - `captures\m10-pastel-sparkles.png` — `--preset pastel_dream --elev 16`: high-key pastel
    look with pink sparkles and soft pink bokeh glows.
  - `captures\m10-ui.png` — live UI window capture in Snow Spires (1264×721 client, 135 fps):
    volumetric overcast sky + snow bokeh behind the Quick shell.
- **Verification:** `--frames 60` smoke exit 0; `VX_D3D12_DEBUG=1 --frames 20` clean (no debug
  messages); `--render` stills ~52–72 ms at 1280×720; 1:1 Diorama White card unchanged (no
  clouds/particles; visual diff vs `still-diorama-card.png` only animated mist/frame timing);
  `--camera iso` and `--camera fly` stills work; live 240-frame runs 134–149 fps (diorama
  baseline ~134, clouds+dust ~144–149, clouds+snow ~141; vsync/tearing, RTX 3060 Laptop);
  memory flat over 20 s idle in Snow Spires radius 5: private bytes `404.1 MB` at 0/5/10/15/20 s
  (working set `251.5 MB`), no leftover process.
- **Known gaps:** no rain/wetness or splash, no vanilla cloud layer option, no cloud shadows
  cast onto terrain (cloud self-shadowing only), no volumetric/god-ray occlusion by clouds (god
  rays stay screen-space from the sun), particles composite after DOF so DOF does not blur them
  per particle depth and they do not feed the bright-pass bloom/god-ray source (they use their
  own soft halos), no ash/petals-specific art presets beyond dust/snow/embers kinds, no
  wind-direction control or collision with blocks, fixed full-res 20-step cloud march (no
  half-res/temporal amortisation), and cloud/particle fields are not yet exposed in the UI
  (preset/CLI only).

### Finishing FX pass: lens flare, light leaks, star filter

- **Params** (`gpu.SceneParams`, appended after `pad4` → 512 B ABI / 576 B `VxSceneGpu`):
  `lens_flare` (0..1.5, default rigs 0..0.50), `leak` (0..1.5, 0..0.45), `leak_phase` (0..1,
  default 0.37), `star_filter` (0..1.5, 0..0.55). Carried by `LightRig` through all 8 preset
  rigs, `time_rig`, `time_in_rig` (keeps the preset's values across the Light slider),
  `apply_filter` (FX pass through), `apply_world_params` and `rig_to_params`; stills
  (`--render` / Render 4K / F9) use the same rig → identical FX.
- **Gpu math** (details in `gpu/README.md` §HDR post chain): the composite runs three FX
  helpers, each with a fast path when its strength is 0:
  - **Lens flare** (`lens_flare_at`, linear HDR pre-exposure, after particles, before bloom add):
    sun position/visibility from `g_lens_sun` (same projection as god rays, but gated only by
    `sun_dir.y > 0.005`, in front of camera, uv in [-0.8, 1.8]); 5-tap scene-depth occlusion at
    the sun pixel (`smoothstep(110, 420, avg distance)` → fades behind trees/mountains); warm
    core glow, faint chromatic halo ring, restrained 6-ray burst, cool-white anamorphic
    horizontal streak, and six low-alpha ghost discs (amber / teal / warm white / rose / amber /
    blue) along the sun→centre axis (t = −0.22, −0.48, −0.86 between sun and centre; +0.36,
    +0.62, +0.94 mirrored beyond centre).
  - **Star filter** (`star_filter_at`, linear HDR pre-exposure): soft half-bloom (`t1`) core +
    6-point rays along 0°/60°/120° (16 taps per side at 3.2 px @720p spacing, weight
    `exp(-k*0.24)`, warm-white horizontal / cool diagonal axes) sampled from crisp HDR
    highlights with an exposure-normalized selective gate (`thr = clamp(1.3 / exposure, 0.9,
    6.0)`) so lit snow, bright sky and clouds stay clean while lanterns, the moon, the sun disc
    and specular glints sparkle.
  - **Light leaks** (`light_leak_at`, display space after tonemap/grade/vignette, before grain):
    three overlapping colour blobs anchored just outside the left / bottom-right / top-right
    edges (amber-orange, rose-magenta, amber↔rose), fbm-warped organic edges drifting slowly
    with `time_seconds`, and anchors/intensity varying periodically with `leak_phase`; screen-
    weighted additive blend with a slight deep-black attenuation so blacks keep their weight.
  - **Composite order:** DOF/tilt-shift → particles → lens flare + star filter (HDR) → bloom +
    halation + god rays → exposure + ACES → contrast/lift/gamma → saturation/mono →
    warmth/tint → underwater tint → vignette → light leaks → grain → FXAA → UI.
- **Rig values** (`lens_flare / leak / leak_phase / star_filter`): see the Look chip list
  above. Golden Hour's default look keeps its subtle flare (0.50), leak (0.12) and star (0.15);
  Diorama White is all zero.
- **`+ Effect` chip / `--fx`:** QuickState `fx_layer` (0 Off, 1 Flare, 2 Leak, 3 Star, 4 All);
  chip cycles Off → Flare → Leak → Star → All → Off with labels `+ Effect`, `FX: Flare`,
  `FX: Leak`, `FX: Star`, `FX: All` and active styling when on. `apply_fx` floors: flare
  `max(base, 0.75)`, leak `max(base, 0.6)`, star `max(base, 0.7)`. `QuickLayout.compute` and
  `draw_quick` both use `fx_layer_label(q.fx_layer)` so the chip width/hit-test stay in sync;
  a preset selection resets the layer to Off (preset baseline FX). `--fx off|flare|leak|star|
  all` applies the same layer after preset/filter (live + stills). Note `--fx off` means "no
  layer override" (the preset's baseline FX remain), matching the chip's Off state.
- **Captures** (1280×720 `--render`, radius 5, CardyCraft unless noted):
  - `captures\m11-lens-flare.png` — `--preset golden_hour --time 17.8 --azimuth 184 --elev 14`:
    sunset sun between the spruces with warm core glow, anamorphic horizontal streak, 6-ray
    burst, faint halo ring and the ghost chain (amber/teal/warm/rose discs) across the snow,
    plus god rays and dust.
  - `captures\m11-star-filter.png` — `--preset starry_night --elev 15 --fx star`: 6-point
    snowflake/cyan sparkles on the lanterns and tower lights, moon starburst, clean snow (no
    haze wash).
  - `captures\m11-light-leak.png` — `--preset pastel_dream --elev 16 --fx all`: organic amber
    leak from the left edge + rose/magenta leak from the right edge over the high-key pastel
    scene, with sparkles and flare.
  - `captures\m11-fx-all.png` — `--preset clean_daylight --elev 12 --fx all`: clean daylight
    with warm/rose edge leaks, subtle sparkles on the arch lights; no snow-field blowout.
  - `captures\m11-ui-fx.png` — live window (1284×741 client, 148 fps) in Golden Hour at
    elev 14 / azimuth 184 after four scripted `PostMessage` clicks on the FX chip: chip
    `FX: All` active, live leaks + flare + sparkles over the world (cycling `+ Effect` →
    `FX: Flare` → `FX: Leak` → `FX: Star` → `FX: All` → `+ Effect` verified with client
    captures; WM_CLOSE exit 0).
  - Extras: `captures\m11-fx-off.png` (Pastel Dream with no FX layer override — A/B vs
    `m11-light-leak.png`), `captures\m11-leak-noir.png` (`noir --fx leak`), `m11-golden-all.png`
    (`golden_hour` + `--fx all`), `m11-star-golden.png` (`golden_hour --fx star`),
    `m11-diorama-1x1.png` (Diorama White 1:1 card, all FX 0 → unchanged).
- **Verification:** `--frames 60` world smoke exit 0 (114 fps, `--fx all`), `VX_D3D12_DEBUG=1
  --frames 20` clean (no debug-layer messages), `--demo gradient` and `--demo mesh` exit 0,
  1280×720 stills 56–72 ms, `--camera iso` and `--camera fly` stills work, 1:1 Diorama card
  unchanged (no FX taps executed), private bytes flat over 20 s idle in world mode with
  `--fx all` at radius 5: `408.0 MB` at 0/5/10/15/20 s (working set `250.5 MB`, 3563 frames,
  150 fps avg), no leftover `voxel.exe` process.
- **Known gaps:** no lens dirt / dust / scratches, no overlay-image or bokeh-overlay layers, no
  custom `.vxshader` effect cards; no 3D spark/orb emitter layers placed by gizmo, no per-layer
  stack UI (visibility/strength/reorder/delete), no stylised effect cards, no chromatic
  aberration or lens distortion, no star-filter point count/size UI (fixed 6-point), no leak
  colour/angle controls beyond `leak_phase`/`leak`, and the FX chip only cycles preset layers
  rather than opening an `FX +` menu.

### M12: Studio workspace + panels + settings persistence

- **Captures** (CardyCraft radius 5/4, 1280×760 outer → 1264×721 client unless noted):
  - `captures\m12-studio-look.png` — Studio mode dark theme, Look tab over the live world:
    48 px rail with 7 tabs, 320 px panel (Preset 2×4 grid with Golden Hour active, Essentials
    sliders/cycles, collapsed Advanced, Reset overrides), camera chip moved right of the panel,
    status bar unchanged.
  - `captures\m12-studio-render.png` — Render tab: 7 output-size presets with 3840×2160 active,
    Target row, Template/Aspect cycles, Output folder, amber `Render still` button, Last saved.
  - `captures\m12-studio-light.png` — Light theme (Settings tab, Appearance → Light active,
    Resolved theme Light) with rail/panel/top bar/status bar all re-themed instantly.
  - `captures\m12-studio-edit.png` — 3840×2160 still saved by the Studio `Render still` button
    after panel edits: Exposure dragged to 1.40×, Cloud cover to 0.88, Particles cycled to Snow
    and FX layer to Flare (visible brighter grade, denser clouds, snow and flare floor; clean
    full-frame template, no UI).
- **Scripted verification** (`PostMessage` clicks/drags/wheel/keys + client-area captures):
  Studio toggle → Look tab; exposure slider drag (1.46×, image brighter, camera not orbited) and
  double-click reset (1.00×); Advanced expand + wheel over panel (content scrolled, scrollbar
  thumb y 92..391 → 175..475, camera unchanged) vs wheel over viewport (zoomed); `Ctrl+1` →
  Quick (dock restored), `Ctrl+2` → Studio; `H` hides/shows both modes; Camera tab Fly/Iso
  buttons (`Fly speed 20 b/s`, `Iso size 60 b`, HUD chip updates), FOV drag (45° → 38° with the
  view narrowing), DOF toggle on (Focus distance row appears, live blur visible); World tab
  `Reload region` prints a second `region:` line (428 ms), `Back to spawn` streams to chunk
  (37, −16); Settings Light/System + `Reset all settings`; Render tab 1024×1024 + Gallery + 1:1 +
  F9 still (`Saved 1024×1024 PNG`, 1,047,411 B gallery still); Quick toggle click from Studio.
- **Persistence relaunch:** with settings enabled, changed Studio settings (Light theme, Snow
  Spires preset, Golden Warm filter, FX Flare, 1:1 aspect, Gallery template, 1024×1024 size,
  `--out <temp>` override) → `settings.json`:
  `{"theme":"light","studio_on":true,"look":"snow_spires","filter":"golden_warm","fx_layer":1,"aspect":"1:1","template":"gallery","still_w":1024,"still_h":1024,"out_dir":"..."}`.
  Relaunching with no flags opened Studio in Light theme with Snow Spires active, Golden Warm
  filter, FX Flare, 1:1/Gallery/1024×1024 restored, settings file row showing the path (the
  test file was removed afterwards; no `settings.json` existed before the test).
- **Checks:** `blood check gpu app` ok, `blood lint gpu app` 0 findings, `blood test` 144 green
  (10 new: LookTweaks apply/clamp/reset/Light-preservation, tabs/sections/row layout/scroll
  clamp, slider mapping/reset, Studio button/cycle/toggle logic, settings JSON round-trip +
  corrupt/partial/unknown-key fallback + normalization, theme resolve, FOV projections,
  tweaks→SceneParams + DOF focus override, path helpers/reset-all), `--frames 60` smoke exit 0 in
  Quick and Studio (129 / 124 fps), `VX_D3D12_DEBUG=1 --frames 20` clean in both, `--demo
  gradient`/`--demo mesh` exit 0, stills unchanged (`m11-lens-flare` setup mean abs diff 0.003
  vs the existing capture), memory flat over 20 s idle in Studio with Look open: private bytes
  `425.5 MB` at 0/5/10/15/20 s (working set 265.0 → 264.0 MB), no leftover `voxel.exe`.
- **Shared helper change:** `gpu.App.ui_draw` now copies up to `UI_MAX_VERTICES` (16,384, the
  native `VX_MAX_UI_VERTICES`) instead of clamping to 4,096 vertices; the native ring/PSO were
  already sized for 16,384, the Studio panel simply exceeded the old Blood-side cap.
- **Known gaps:** no popovers/menus/tooltips, no text-field editing for credits/mark/logo or
  logo visibility toggle (read-only rows from CLI args), no image/logo path picker or open-folder
  shell action (rows show the paths only), no recipe thumbnails / hover previews (Recipes exist
  as a button grid from M13), no watermark layer
  stack or placement gizmos, no Finishing layer stack (reorder/delete/visibility) or camera-filter
  preview cards, no adapter/quality/present-mode selectors or keybinding editor, no recent worlds
  / reopen-last-world, no `System` OS light/dark detection (resolves to dark), no search box,
  no undo/redo, no `Tab` between Studio tabs, no preset "Save as…"/custom presets, and live
  tweaks/time-of-day aren't persisted in `settings.json` (only the fields listed above).
- **Locked-but-visible:** tab/panel content is clipped manually per row (no scissor), so a row
  that only partially fits the viewport is hidden until fully visible; very narrow windows keep
  the fixed 368 px shell width.

### M13: Recipes, Find a shot, full aspect set

- **Aspect set (`FrameAspect`):** six presets — 16:9 (`Wide16x9`, default full viewport),
  1:1 (`Square1x1`), 4:5 (`Portrait4x5`), 3:2 (`Landscape3x2`), 9:16 (`Tall9x16`), 2.39:1
  (`Cinema239`); `next`/`prev`/`toggled` cycle, `label()` gives `16:9` / `1:1` / `4:5` / `3:2` /
  `9:16` / `2.39:1`, `ratio()` 16/9, 1, 0.8, 1.5, 9/16, 2.39. `--aspect` and settings accept all
  six labels + lenient aliases; settings normalize unknown values back to `16:9`. Default still
  sizes: 16:9 3840×2160, 1:1 2048×2048, 4:5 2160×2700, 3:2 3240×2160, 9:16 2160×3840, 2.39:1
  3840×1608; templates follow aspect (1:1 → Gallery, 2.39:1 → Cinema, others → Clean).
- **Live frame guide:** `frame_rect` fits the aspect into the band between top bar and dock
  band (16:9 = full canvas); `draw_frame_guide` draws dim strips outside (left/right for 1:1,
  4:5, 3:2, 9:16; top/bottom for 2.39:1), the 3 % inset white hairline and the `credits`/`logo`
  placeholders inside the frame; Studio skips the guide. Aspect chip shows the label and active
  accent hairline whenever non-16:9; Studio Overlay/Render aspect cycles step forward/back
  through all six.
- **Recipes:** the 7 bundles in the table above are applied by the Quick recipe chip (cycles +
  applies), the Studio → Look → Recipes 2-column grid, and `--recipe ID` (ids/display names/
  keywords). Applying resets the look via `set_look` (clears filter/FX/time/tweaks), then sets
  filter, FX layer, aspect, explicit still template, time override, orbit framing, FOV and
  recipe tweaks (`has_dof_enabled`/`aperture`/`max_blur`, `tilt_shift`, `water_reflection`,
  particles kind/amount, `lens_flare`, `exposure_mul`); a Fly pose is re-derived from the
  recipe orbit so stills/live match; a recipe is one-shot (manual edits leave the other bits).
  `recipe_active` highlights the recipe chip/grid button while its look + aspect are still in
  effect. Capture-driven tuning vs. the first suggested values: Close-up Portrait aperture
  0.85 / max blur 8 (was 1.1 / 10 — macro blur swallowed the arch), Ocean View az 65° / elev 9°
  (centres the compound under a big sky; CardyCraft has no open ocean near spawn), Vertical
  Story elev 18° / distance 28 / aperture 0.32 / max blur 5 / exposure ×0.86 (larger subject,
  tamed the pastel highlight blow-out).
- **Find a shot:** `block_is_interesting` / `shot_block_weight` classify build blocks vs natural
  terrain; `scan_shots_into` accumulates per-chunk count/score/center/dominant-block stats,
  `select_shot_indices` ranks by score and applies horizontal NMS with adaptive radius
  (`shot_suppress_radius`: 24-block base, `2*sqrt(count)` for hubs), then up to 16 ranked
  clusters are camera-clearance checked (orbit eye cell + 4 samples along the first 40 % of the
  sight line must be air) so up to 5 candidates remain. Quick canvas chip `Find a shot` /
  `Find a shot ▾` / `Shot i/N ▾` (click = next candidate, accent hairline when applied),
  `Ctrl+Shift+F` cycles, Studio → World → Find a shot lists candidates + `Next shot`, CLI
  `--shot N` applies candidate N after the startup load. Applying switches Fly/Iso → Orbit,
  pivot = candidate center (Y clamped base ±40), azimuth 41.25°, elevation 30°, distance
  `24 + sqrt(count)` clamped 26..55, toast `"<Block> · N blocks"`, look/time/filter/FX/tweaks
  untouched; candidates refresh on region reload with the index clamped.
- **CardyCraft radius 5 (spawn region chunk (31, 56), pivot player (499.3, 68.4, 899.8)):**
  `shots: 5 candidates (top: oak_wood x1456 at (585.0, 83.8, 899.8))`; full list printed at load:
  1. `oak_wood` ×1456 at (585.0, 83.8, 899.8) chunk (36, 56)
  2. `prismarine` ×853 at (439.9, 84.8, 905.6) chunk (27, 56)
  3. `spruce_wood` ×389 at (493.1, 83.9, 935.2) chunk (30, 58)
  4. `spruce_wood` ×208 at (538.5, 71.1, 821.1) chunk (33, 51)
  5. `spruce_wood` ×170 at (451.4, 72.0, 823.4) chunk (28, 51)
  (the world's hub is a forest of giant decorated spruce/oak trees built from wood, prismarine,
  glazed terracotta and planks; the top candidate frames the giant hub tree with the garden
  compound at lower right). Naive 24-block NMS paired with big-cluster radius + eye/ray clearance
  prevents later candidates whose 3/4 orbit eye would start inside a neighbouring canopy.
- **Captures** (CardyCraft radius 5, `--no-settings`, `--render` unless noted):
  - `captures\m13-recipe-diorama.png` — `--recipe diorama_card --size 1536x1536`: Diorama White
    studio card, mist cloud sea, tilt-shift edges, gallery border inset 3 %, credits/logo
    placeholders.
  - `captures\m13-recipe-cinematic.png` — `--recipe cinematic_vista --size 1600x670`: 2.39:1
    native scope vista (Cinema template, full-bleed no bars at native aspect), Golden Hour at
    17:48, Golden Warm filter, strong lens flare + god rays + sun between the spruces; extra
    `captures\m13-recipe-cinematic-bars.png` (`--size 1600x900`) shows the same recipe's Cinema
    letterbox bars top/bottom on a 16:9 output.
  - `captures\m13-recipe-portrait.png` — `--recipe close_up_portrait --size 1280x720`: Clean
    Daylight + Portrait 400, fov 38°/distance 18° on the compound, DOF on (aperture 0.85,
    max blur 8), clean 16:9.
  - `captures\m13-recipe-vertical.png` — `--recipe vertical_story --size 720x1280`: Pastel Dream
    9:16 clean vertical, subtle DOF, pink sparkles, exposure ×0.86.
  - `captures\m13-recipe-night.png` — `--recipe night_hub_poster --size 1280x1280`: Starry Night
    1:1 gallery card, star filter sparkles on lanterns, dust bokeh, moon.
  - `captures\m13-recipe-snow.png` — `--recipe snow_postcard --size 1440x960`: Snow Spires 3:2
    clean postcard, overcast sky, falling snow bokeh.
  - `captures\m13-recipe-ocean.png` — `--recipe ocean_view --size 1280x720`: Clean Daylight low
    wide vista (elev 9°, az 65°) with the water-reflection 1.45 tweak (extra capture).
  - `captures\m13-aspect-916.png` — live window (1280×760 client, `--aspect 9:16`): tall 9:16
    frame guide with dim left/right, hairline border + credits/logo placeholders, aspect chip
    `9:16 ▾` active, Find a shot chip `Find a shot ▾`.
  - `captures\m13-find-a-shot.png` — live window (`--shot 1`, captured before the toast fades):
    chip `Shot 1/5 ▾` with accent hairline, view re-framed on the top candidate (giant hub tree
    + compound), status-bar toast `Oak Wood · 1456 blocks`, look/filter/FX unchanged.
- **Scripted interaction** (PostMessage clicks/keys + client-area captures, 1280×760 client,
  radius 5, `--no-settings`): Find-a-shot chip click → `Shot 1/5 ▾` + toast `Oak Wood · 1456
  blocks` (relaunchless flow; row reloads around the new focus and refreshes candidates),
  second click → `Shot 2/5 ▾` (`Light Blue Glazed Terracotta · 420 blocks`, tree cluster view),
  `Ctrl+Shift+F` → `Shot 3/5 ▾`, recipe chip click → `Cinematic Vista` (chip active, look
  `Custom ▾` 17:48, filter `Golden Warm ▾`, FX `FX: Flare`, aspect `2.39:1 ▾` with crop-band
  guide, recipe chip `Cinematic Vista`), second click → `Close-up Portrait` (look `Clean
  Daylight ▾`, filter `Portrait 400 ▾`, aspect 16:9, 12:00, DOF blur visible); WM_CLOSE exit 0,
  no leftover voxel process. Studio World tab capture shows the `Find a shot` section listing
  `Oak Wood · 1456 blocks`, `Prismarine · 853 blocks`, `Spruce Wood · 389 blocks`, … + `Next
  shot`.
- **Checks:** `blood check gpu app` ok, `blood lint gpu app` 0 findings, `blood test` 151 green
  (7 new: aspect set/labels/ratios/six-step cycle/--aspect parsing/frame-rect geometry for all
  six; still view-proj vertical FOV for 9:16/4:5/3:2/2.39:1; gallery full-frame at 3:2/4:5,
  cinema native no bars + narrower bars, clean vertical; recipe definitions/resolution; recipe
  apply state per bundle + ticks; `block_is_interesting` true/false + weights; candidate ranking
  + adaptive NMS; Find-a-shot state/cycle/clamp/Fly-Iso switch/Studio buttons/World rows),
  `--frames 60` exit 0 (Quick 104 fps, Studio 114 fps, `--recipe cinematic_vista` 138 fps),
  `VX_D3D12_DEBUG=1 --frames 20` clean in Quick, Studio and `--shot 2`, `--demo mesh` /
  `--demo gradient` exit 0, 1:1 Diorama White gallery card re-rendered with the old flags is
  visually identical (mean abs diff 1.3/255 sampled vs the existing animated-mist capture; the
  `--recipe diorama_card` 2048×2048 still with credits+logo differs by 0.34/255 from the old
  flow), still sizes 59–131 ms, memory flat over 20 s idle radius 5 Quick: private bytes
  `408.2 MB` at 0/5/10/15/20 s (working set 251.5 MB), no leftover `voxel.exe`.
- **Known gaps:** no recipe thumbnails / hover previews (recipes are text buttons + one-shot
  bundles), no true floating-diorama clip-region cut-outs (Diorama Card still uses the Studio
  White backdrop + mist band), no widescreen exclusive 21:9 or custom aspect input beyond the
  six presets, no live guide for the chosen still template (gallery / cinema bars are previewed
  only as the generic aspect frame), no thumbnail rendering for shot chips/Studio rows and no
  hover preview of another candidate (the chip only cycles), Find-a-shot clusters are chunk-
  granular (large builds straddling chunks split into several clusters; adaptive NMS + camera
  clearance skip bad frames but no true build segmentation or player-placed block tracking
  exists), Find-a-shot does not apply a suggested look/recipe (camera framing only, per the
  M13 scope) and has no clip-region fit, candidates refresh after a streaming reload so indices
  can refer to a different list, the 22 `scene` presets are still not expanded beyond the 8
  baked rigs, and the Ocean View recipe has no open ocean in CardyCraft to showcase water
  reflections (verified via the rig tweak + low wide framing).

### Quick mode visuals / known gaps

- No popovers/menus, no recipe thumbnails, no effect/logo layers beyond the
  `+ Effect` FX layer cycle (lens flare / light leak / star filter), no watermarks beyond one
  credits line + one logo/mark. Output now covers accumulation (`--samples` 1..32), PNG/JPG/WebP,
  transparent-background PNG, batch render and headless CLI (`M14` section below); still open:
  named shots list/save/re-render, time-budget accumulation with progress/cancel, per-format
  quality sliders in the UI (JPG quality is CLI/settings only), EXR/16-bit output. The live 1:1
  guide still shows the `credits` / `logo` text placeholders (the logo image is drawn in
  exported stills only).
- No scissor/clipping in the UI batch: everything is placed to stay on screen; very narrow
  windows clamp the dock width and controls may overlap instead of scrolling.
- Physical pixels only (no DPI scaling of the UI); font falls back Geist → Segoe UI Variable
  Text → Segoe UI with Segoe UI / Segoe UI Symbol for symbols (`▾ ⋯ × ·`).
- `--frames N` with world mode is the smoke path (`captures\m5-ui.png`,
  `captures\m5-ui-1x1.png`, `captures\m5-water.png`, `captures\m5-sky.png` and
  `captures\m5-night.png` were captured from a 1280×760 outer window → 1264×721 client).
- Water has screen-space reflections + caustics + foam + calm/ocean moods (no planar mirror
  pass, no wave geometry); clouds are a ray-marched volumetric slab (no vanilla cloud layer, no
  terrain cloud shadows, no cloud occlusion of god rays). Post is bloom + god rays + ACES +
  grade + camera filters + DOF/tilt-shift + particle overlay + film grain + FXAA (single-pass
  12-tap DOF scatter, no bokeh blades, no live TAA; stills can supersample with `--samples`).
  Backdrop override is Sky / StudioWhite / Solid / Gradient / Transparent (alpha matte; no
  image backdrop yet), mist is a height-fog
  band with cheap 2D noise (not volumetric, no sun-lighting/shadowing); snow/dust/ember
  particles exist (no rain/wetness), and there are no lens flares, light leaks or clip regions yet.
- **Camera / streaming known gaps:** region streaming is synchronous (a 0.5–0.75 s hitch per
  reload at radius 5; no async background streaming or prefetch ring in the camera direction,
  no separate LOD, no fixed-box region lock yet), re-centering loads a full square of chunks
  rather than only the new ring, and the transient CPU peak during a reload is ~2× one region
  while old and new bake tables coexist. No Walk mode (gravity/collision), no click-pick focus
  (`F`), no `F11` fullscreen, no `P` time-lapse, no `V` compare, no camera bookmarks/paths, no
  smooth interpolation on mode switch (state is converted so the view does not jump), and Fly
  has no world-Y clamp. Presets are baked rigs in `app/quick_mode.blood` (the 22 scene presets
  exist in `scene` but only these 8 are wired to the chip/`--preset`); recipes are the 7
  one-click bundles described in "M13" above.

### M14: Output remainder — accumulation, JPG/WebP, transparent PNG, batch, headless, clipboard

- **Accumulation (`--samples N`, 1..32, default 1; Studio Samples cycle 1/4/8/16):**
  - Pure helpers in `app/still.blood`: `halton(i, base)` (radical inverse), `sample_jitter(s)`
    = `(Halton(s+1, 2) - 0.5, Halton(s+1, 3) - 0.5)` px in `[-0.5, 0.5)`, and
    `jitter_view_proj(vp, jx, jy, w, h)` which adds sub-pixel clip-space jitter to the
    column-major view-projection: `row0 += (jx*2/w) * row3`, `row1 -= (jy*2/h) * row3` (NDC y is
    up, pixel y is down; element `(r, c)` lives at `c*4 + r`). A single sample (1) is the
    unjittered direct GPU path (identical to the legacy still); `N >= 2` uses the sequence.
  - `render_still_encoded` renders N full stills (each its own temporary GPU targets through
    `App.still_render`; the overlay/logo are identical in every sample), decodes each sample's
    sRGB RGB bytes through a 256-entry linear LUT into one `Vec<f32>` accumulator (`W*H*4`:
    linear R, G, B + linear coverage alpha; 33 MB at 1080p, 133 MB at 4K, transient per still),
    averages in linear light and re-encodes with the exact sRGB curve (round-trips all 256
    8-bit values — covered by a unit test); alpha averages coverage and is kept for
    transparent output.
  - Timings (CardyCraft radius 4, headless, PNG, `--clock 2.0`): 1920×1080 samples 1 = 111 ms,
    samples 8 = 523 ms; 3840×2160 samples 1 = 397 ms, samples 8 = 2169 ms (8× GPU renders +
    linear resolve/encode; far below the 15 s 4K budget).
- **JPG / WebP (`StillFormat`, `--format`, `--quality`; Studio Format cycle):**
  `render_still_encoded` encodes with `pkg/image`: `png_encode` (RGB8 when opaque, RGBA8 when any
  pixel alpha < 255), `jpeg_encode` (baseline 4:4:4, quality 1..100, default 92; alpha discarded
  — transparent mattes are flattened over white with `flatten_rgba`) and `webp_encode` (lossless
  VP8L, keeps alpha, ignores quality — the `pkg/image` WebP encoder has no quality parameter).
  In-app names use the format extension; toast `Saved <W>×<H> PNG|JPG|WebP`. `--render PATH`
  infers JPG/WebP from the path extension when `--format` is absent.
- **Transparent background (`--transparent`, Studio "Transparent bg"):**
  `SceneParams.backdrop_kind = 4` (`gpu.BACKDROP_TRANSPARENT`): HDR clear alpha 0, `sky_ps`
  returns `(0, 0, 0, 0)`, `world_ps` writes alpha 1 for surviving fragments (cutout `clip` still
  discards alpha < 0.5 so sky shows through), water/glass writes alpha 1; composite reads
  `hdr_scene.a` as scene coverage, averages it in the DOF scatter, outputs `out.a = coverage`
  when backdrop 4 (else 1.0), FXAA carries alpha with its tap weights; the premultiplied UI
  overlay composites credits/logo/borders into alpha; readback copies A. RGB of covered pixels
  is graded with the black matte sky contributing 0, so partial-coverage edges composite cleanly
  as straight alpha over any background. Live preview: Transparent bg shows the backdrop as
  black/clear (alpha 0 renders black on the swapchain).
- **Batch:**
  - CLI `--batch DIR` (+ `--batch-recipes a,b,c`, `--batch-size WxH` / `--size`, `--template`,
    format/quality/samples/transparent, `--headless`): after warm-up the loop steps one recipe
    per iteration — applies `apply_recipe`, re-selects the nearest-64 emissive lights for the
    recipe camera, renders at `default_still_size(recipe aspect)` or the size override and saves
    `<DIR>\<n>-<recipe-id>.<ext>` with n = canonical 1-based recipe index. Prints
    `batch: n/7 <recipe> -> <path> (<ms> ms)` and `batch done: 7 files in X ms`; exits 0 (5 on
    failure); restores the pre-batch look/camera/frame before exit so settings.json is not left
    on the last recipe.
  - In-app Studio → Render `Render batch`: one-recipe-per-frame queue in the render loop
    (`QuickState.batch_active/batch_pos/batch_saved/batch_failed`), each recipe rendered at a
    1280-px long-edge preview of its own aspect (`batch_preview_size`: 1280×720, 1280×1280,
    1024×1280, 1280×853, 720×1280, 1280×536) with the current format/samples/quality/
    transparent/output folder; toasts `Rendered n/7`, final `Batch: 7 saved`; the pre-batch
    QuickState (look/time/filter/FX/aspect/template/recipe flag/orbit/FOV/Fly pose/tweaks) is
    snapshotted and restored after the 7th recipe; clipboard copy is disabled after a batch
    until the next PNG still.
- **Headless (`--headless`):** `VX_APP_HIDDEN = 0x4` on `vx_app_create` skips `ShowWindow`; the
  frame pump, swapchain and offscreen still paths are unchanged, so output is byte-identical
  to a windowed run (verified by SHA-256 with `--clock`).
- **Clipboard + open folder:** native `vx_clipboard_copy_png(bytes, len)` (registered `"PNG"`
  clipboard format; pasted as an image by browsers/Word/Slack/Discord) and
  `vx_open_folder(path)` (`ShellExecuteW("open")`); Blood `App.copy_png(bytes)` /
  `App.open_folder(path)`. Studio `Copy last still` / `Ctrl+C` copy the PNG bytes kept from the
  last in-app PNG still (`can_copy_png`; a JPG/WebP save or a batch clears them → toast
  `Copy needs a PNG still`); `Open folder` creates and opens the effective output folder.
- **`--clock S`** overrides the still animation clock (cloud drift, water ripples, particles,
  film grain) for reproducible stills and windowed-vs-headless/byte comparisons.
- **Tests:** 7 new tests (158 total): Halton base-2/3 values, jitter range + zero-centred mean
  over 256 samples, `jitter_view_proj` row math / 2-W scaling / pixel-offset projection / zero
  guards, sRGB↔linear round-trip for all 256 bytes + linear-light averaging (black+white →
  sRGB 188 not 128) + alpha coverage + single-sample identity, format parse/extensions/titles/
  cycles/path inference/naming, samples + quality parse/clamp/cycles, batch recipe order/naming/
  subset parsing/preview sizes, Studio Render tab rows + controls + settings round-trip/
  normalization/reset.
- **Checks:** `blood check gpu app` ok, `blood lint gpu app` 0 findings, `blood test` 158
  green; `--frames 60` exit 0 (Quick 119.5 fps, Studio 118.1 fps, headless `--frames 10`
  132.5 fps); `VX_D3D12_DEBUG=1 --frames 20` clean; debug layer clean for transparent +
  samples=4 and batch WebP samples=2; `--demo mesh` / `--demo gradient` exit 0; CLI validation
  exits 2 (`--samples 0|33|abc`, `--quality 0|101`, `--format gif`, `--batch-recipes` without
  `--batch`, `--batch` without `--world`, unknown recipe in `--batch-recipes`, `--batch-size`
  without `--batch`, `--clock -1`, `--render` + `--batch`).
- **CLI numbers:**
  - JPG `--format jpg --quality 90` 1280×720: header `FF D8 FF E0 … FF D9`, decoded by .NET as
    1280×720 JPEG (extension-inferred `.jpeg` too). WebP 1280×720: `52 49 46 46 … 57 45 42 50
    56 50 38 4C` (RIFF / WEBP / VP8L); `--transparent --format webp` and `--transparent
    --format jpg` (flattened over white: sky pixel = 255,255,255) both exit 0.
  - Transparent 1024×576 (`--preset clean_daylight --elev 8 --time 12`): RGBA PNG (alpha 0 =
    15.6 % sky, alpha 255 = 81.8 % world/water, partial = 2.55 % FXAA/cutout edges); centre
    world pixel alpha 255, sky pixels alpha 0; composited over a magenta checker
    (`captures\m14-transparent.png`) shows clean tree cutouts and no dark fringe.
  - Batch headless 7 recipes at 1280×720 (`--clock 2.0`): `batch done: 7 files in 404 ms`
    (50–56 ms each), files `1-diorama_card.png` … `7-vertical_story.png`; windowed subset
    `--batch-recipes ocean_view,snow_postcard` wrote byte-identical `6-ocean_view.png` /
    `5-snow_postcard.png` (SHA-256 match).
  - Headless vs windowed `--render` 1280×720 `--clock 2.0`: byte-identical PNG (SHA-256
    `F9FE099E…B6925`), exit 0, wall ~1.1 s vs ~1.2 s.
  - Memory: 20 s idle radius 4: private 350.8 / 350.8 / 350.9 / 350.9 / 350.9 MB at
    0/5/10/15/20 s (working set 209.3 MB flat); 4× F9 1920×1080: 355 → 440.6 → 467.9 → 467.9
    → 459.5 MB, 369.9 MB 2 s after the last still (bounded, no growth across stills); 3× F9
    with samples=4 at 1080p: 351.2 → 467.7 → 459.3 → 459.3 MB, 364.8 MB after 2 s.
  - Settings: Studio clicks (Format JPG, Samples 4, Transparent on) wrote
    `"samples":4,"format":"jpg","quality":92,"transparent":true`; relaunch restored JPG / 4 /
    On in the Render tab.
  - Scripted UI (PostMessage): F9 with JPG + 4 samples → `still saved: …jpg (1280x720, samples
    4, 158 ms)` + toast `Saved 1280×720 JPG`; in-app Render batch wrote 7 JPGs at per-recipe
    aspects (1280×1280, 1280×536, 1280×720, 1280×1280, 1280×853, 1280×720, 720×1280), toast
    `Batch: 7 saved`, look restored to Golden Hour; PNG session: F9 → Copy last still → Windows
    clipboard `"PNG"` format held the exact 284,402 PNG bytes (header `89 50 4E 47`), Ctrl+C
    copied again, Open folder opened Explorer at `captures\m14-out2` (closed after the check),
    exit 0.
- **Captures** (`captures\`):
  - `m14-accum-s1.png` / `m14-accum-s8.png` — 1920×1080 samples 1 vs 8; `m14-accum-crop.png` —
    3× nearest crop side-by-side at (840, 0): left 1 sample, right 8 samples (tree/leaf edges
    visibly smoother; sampled mean abs diff 1.20/255).
  - `m14-transparent-raw.png` — raw RGBA PNG alpha matte; `m14-transparent.png` — the same
    composited over a magenta / dark-magenta checker.
  - `m14-fmt.jpg`, `m14-fmt.webp` — 1280×720 JPG and lossless WebP exports.
  - `m14-batch-sheet.png` + `captures\batch\1-diorama_card.png` … `7-vertical_story.png` —
    contact sheet and files of the 7 CLI batch stills.
  - UI: `m14-ui-render.png` (Studio Render tab: Format JPG, Samples 4, Transparent bg On,
    Render batch / Copy last still / Open folder rows), `m14-ui-render-save.png` (scrolled,
    Last saved row), `m14-ui-f9-jpg.png` (toast `Saved 1280×720 JPG`), `m14-ui-copy-png.png`
    (Copy last still active + toast `Copied still to clipboard`), `m14-ui-open-folder.png`
    (toast `Opened output folder`), `m14-ui-batch-done.png` (toast `Batch: 7 saved`, Last saved
    `7-vertical_story.jpg`, Golden Hour restored), `m14-ui-settings-reload.png` (relaunch
    restoring JPG / 4 / On).
- **Known gaps:** transparent mattes keep graded RGB behind alpha 0 and bloom/flare/particles/
  light leaks add no coverage, so those glows disappear over a transparent sky after
  compositing; WebP is lossless only (`pkg/image` has no lossy WebP encoder; `--quality` affects
  JPG only and has no Studio row yet); accumulation is sample-count based (no time budget /
  progress / cancel, no tiled 8K accumulation, no EXR/16-bit output); JPG is baseline 4:4:4;
  batch overwrites deterministic file names (no `-2` suffix); in-app batch previews are
  1280-long-edge and each recipe frame blocks briefly (GPU still ~50-150 ms); clipboard holds
  only the last in-app PNG still (not JPG/WebP or batch files); named shots / saved-shot list
  is still open; headless still creates a hidden Win32 window (not a windowless device path).

## Path-traced stills (DXR 1.1, M16)

Opt-in **path-traced offscreen stills** on DXR 1.1 hardware (RTX 3060 Laptop: raytracing tier 1.2).
The live viewport and the default still renderer stay raster; `--renderer pathtrace` (alias
`--pathtrace`) switches stills to the native DXR pipeline in `gpu/shaders/pathtrace.hlsl` +
`pathtrace_resolve.hlsl`.

- **Flags:** `--renderer raster|pathtrace` (aliases `pt`, `path_traced`, `path-traced`, `dxr`;
  exit 2 otherwise), `--pathtrace` (alias for `--renderer pathtrace`), `--pt-samples N` (1..512,
  default 32; exit 2 otherwise), `--pt-bounces N` (1..4, default 2; exit 2 otherwise). Precedence
  is CLI > loaded settings > defaults. When the renderer is PathTrace the live still request
  fills `SceneParams.pt_samples` / `pt_bounces`; the raster `--samples` CPU accumulation is
  ignored for PT stills (PT accumulates its own `pt_samples` per pixel on the GPU). `--frames`,
  the live viewport, recipes, `--batch`, the overlay/logo/format/transparent tail and the
  output paths are shared with raster.
- **Log / fallback:** the load line now reports `dxr: tier 1.2` (or `dxr: unavailable`) and the
  summary repeats it; `Stats.dxr` / `Stats.dxr_tier` expose the same. When DXR 1.1 is missing,
  `VX_NO_DXR=1` is set, pipeline init failed or there are no opaque draws, the app prints
  `note: DXR 1.1 path tracing is unavailable on this adapter; stills fall back to raster` (and
  the shim logs `still: path tracing unavailable (...); falling back to raster`), stills use the
  raster renderer and exit 0. Saved PT stills print
  `still saved: <path> (WxH, pathtrace N spp + denoise, M ms)` (the ` + denoise` tag is omitted
  when the denoiser is off; M16 printed `pathtrace N spp`); raster stills keep
  `(WxH, samples N, M ms)`.
- **Studio → Render:** Presentation gains a **Renderer** cycle (`Raster` ↔ `Path traced (DXR)`,
  active hairline for PT), a **DXR path tracing** read-only info row (`DXR tier 1.2` or
  `unavailable`, rebuilt at the 0.5 s title cadence from `Stats`), and - only while the renderer
  is `Path traced (DXR)` - **PT samples** cycle (8 / 16 / 32 / 64, default 32), **PT bounces**
  cycle (1 / 2 / 3, default 2) and (M21) the **PT denoise** toggle (On default). In-app
  `Render still`, `Render 4K` (F9), the Render-tab primary button and the in-app `Render batch`
  queue all use the selected renderer (PT batch previews render at the 1280-long-edge recipe
  preview size). `Reset all settings` restores Raster / 32 / 2 / denoise On.
- **Settings:** `AppSettings` gains `renderer` (`"raster"` | `"pathtrace"`; unknown → `"raster"`),
  `pt_samples` (clamped 1..512) and `pt_bounces` (clamped 1..4), saved/loaded with
  `settings.json`; older partial files take the defaults `"raster"` / 32 / 2.
- **What the path tracer renders:** unidirectional path tracing over the opaque + translucent
  still draw lists (TLAS instances = draws, one BLAS per unique mesh from the cached unified
  vertex/index buffers): camera rays with Halton(2,3) jitter, analytic sky / studio-white / solid
  / gradient / transparent backdrops (sky includes the analytic gradient, sun halo+disc, moon,
  stars and an approximate single-plane cloud layer), cone-sampled soft sun shadows, up to 64
  local emissive point lights with real shadowed pools (lanterns/glowstone), textured sRGB
  albedo + vertex tint, AO bits, emissive surface glow (gain ×3), metal flag (reduced diffuse +
  GGX specular), cutout leaves/plants via AnyHit alpha test, cosine-weighted diffuse bounces up
  to `pt_bounces`, and water/glass/ice as Fresnel reflection + tinted straight-through
  transmission with transparent shadows and rippled water normals. `pt_samples` dispatches
  accumulate into an RGBA32F buffer; the resolve pass writes linear HDR into the still HDR
  target and the existing post chain applies bloom / god rays / FX / particles / exposure / ACES /
  grade / vignette / grain, followed by the existing overlay, logo and readback tail (so
  templates, credits, logo images, PNG/JPG/WebP, transparent matte and batch naming all work).
  PT stills disable DOF/tilt-shift and FXAA (accumulation supplies anti-aliasing).
- **Known gaps:** stills only (no live PT, no denoiser - residual grain in dark indirect areas at
  16-32 spp; use 64+); BLAS/TLAS rebuilt per still (the unified geometry cache ~130 MB at
  radius 5 is reused across stills and freed on mesh upload/destroy or exit); no DOF/tilt-shift
  parity; lens-flare occlusion reads the unused PT depth (flare not occluded by geometry);
  sky clouds are approximate (no volumetric cloud march, no mist band/cloud sea / cloud
  spreads); no micro-PBR derived normals, foliage translucency, caustics, water absorption or
  refraction bending; translucent shadows pass straight through; 4K PT uses a 133 MB transient
  accumulation buffer; `VX_NO_DXR=1` exercises the raster fallback.
- **Verification (CardyCraft radius 5, RTX 3060 Laptop, `--no-settings`, GPU still time /
  end-to-end save time):** 1280×720 golden view: 16 spp 405/454 ms, 32 spp 615/664 ms, 64 spp
  954/1009 ms; 1920×1080 32 spp 1142/1248 ms; raster 1280×720 still 17/56 ms; first PT still
  builds the geometry cache (~130 MB, ~500 ms load-side copy; subsequent stills reuse it).
  D3D12 debug layer (`VX_D3D12_DEBUG=1`): 0 errors and no new warnings for PT (only the
  pre-existing "ClearRenderTargetView without a clear value" warnings from temporary still
  targets, identical to raster). Memory: 20 s idle in Studio Render tab with PT selected flat
  (468.9 MB private / 335.6 MB WS); five consecutive F9 PT stills at 1280×720 16 spp peaked at
  881.8 → 899.1 → 913.2 → 913.2 → 913.2 MB and settled to ~687 MB after 2 s idle (bounded peak,
  geometry cache retained). Captures: `m16-raster-golden.png` / `m16-pathtrace-golden.png`
  (same golden-hour view: soft sun penumbra, sky-filled blue shadow bounce, warm/blue colour
  bleed, soft cloud-sky approximation vs raster clouds/flare), `m16-pathtrace-diorama.png`
  (1024×1024 gallery card on studio white: cutout trees, soft contact shadows; flat white
  backdrop instead of raster mist cloud sea), `m16-pathtrace-night.png` (Starry Night, 64 spp:
  real shadowed lantern light pools at the hub, emissive glow, stars/moon, star-filter
  sparkles), `m16-ui-render-pt.png` (Studio Render tab: Renderer `Path traced (DXR)`, DXR tier
  1.2, PT samples 32, PT bounces 2). Tests: +1 test (`pathtrace renderer: parsing, clamping,
  studio cycles, settings, dxr label`) covering renderer arg parsing/titles/cycles, PT
  samples/bounces parsing/clamping/Studio cycles, DXR tier label, settings round-trip +
  normalization, Studio Render rows (PT rows only when PT selected) and reset defaults.

## Diorama clip region (M17)

Cuts the loaded world to a vertical cylinder or axis-aligned box with an inclusive world-Y range:
blocks outside are treated exactly like air by the mesher and every region scan, so a build
floats as an isolated diorama with hard cut walls, a closed underside, the studio backdrop +
mist cloud sea below, and no terrain running out to the frame edge.

### Model (`app/clip.blood`, pure, tested)

- `ClipRegion { enabled, shape, cx, cz, radius, half_w, half_d, bottom_y, top_y }` — block
  `(x, y, z)` is the cell whose centre is `(x+0.5, y+0.5, z+0.5)`. Cylinder:
  `dx^2 + dz^2 <= radius^2` around `(cx, cz)`; box: `|dx| <= half_w && |dz| <= half_d`; Y range
  `bottom_y <= y <= top_y` inclusive. A block on the boundary (`<=`) is kept.
- `clip_active` (enabled, positive extents, `bottom_y <= top_y`), `clip_contains` (disabled →
  true), `clip_chunk_maybe_intersects` (conservative chunk XZ overlap), `clip_bounds`
  (inclusive AABB; conservative square for cylinders; private helper), `clip_from_pivot`
  (center = pivot XZ, Y = `[floor(pivot.y)+bottom_off, floor(pivot.y)+top_off]`),
  `clip_same` (disabled clips compare equal so pivot moves never remesh an off clip),
  `clip_to_mesh` (→ `mesh.MeshClip`, disabled when not active), `clip_describe`/`clip_fmt`
  (`cylinder r=24 center=(499.3,899.8) y=[54..98]` / `box 28x22 center=(499,899.8) y=[56..98]`),
  `resolve_clip_shape_arg`, `parse_clip_arg` / `parse_clip_y_arg` / `parse_clip_center_arg`.
- Default framing constants: cylinder r=26, box 28×22, bottom offset −14, top offset +34;
  Studio slider ranges radius/half 8..120 b, bottom −80..0 b, top 0..120 b; settings/CLI accept
  extents 1..512 and offsets −200..200.

### Mesher clip support (`mesh/clip.blood`, `mesh/mesher.blood`)

- `mesh.MeshClip { enabled, shape (0 cyl, 1 box), cx, cz, radius_sq, half_w, half_d, bottom_y,
  top_y }` with `MeshClip.none()`, `MeshClip.contains(clip, x, y, z)` (world block coords,
  integer compares + precomputed `radius_sq`; disabled clip returns true immediately) and
  `MeshClip.chunk_intersects(cx, cz)`.
- New entry points `mesh_chunk_clip(chunk, world, table, tint, clip, ov)` and
  `mesh_chunk_at_clip(world, cx, cz, table, tint, clip, ov)`; existing `mesh_chunk*` /
  `mesh_chunk_at*` signatures are unchanged (they pass `MeshClip.none()`).
- Fully-outside chunks return empty buffers before allocating; sections whose Y range is
  outside `[bottom_y, top_y]` are skipped; cells outside the clip are never emitted. When the
  clip is enabled the per-section 4096-cell info grid is always built and holds `0` (air) for
  clipped cells (even for uniform sections); `neighbor_info` returns `0` for any neighbour
  cell outside the clip (across section/chunk borders), before material overrides are
  evaluated. So cut-boundary blocks emit faces toward the cut side (sealed walls, bottom cut
  face at `bottom_y`, top cut face at `top_y`), clipped-out blocks never occlude or darken AO,
  and overrides still work on the remaining blocks. With `clip.enabled == false` every new
  branch is gated off (no-clip meshing is unchanged: radius-4 geometry is still 607,395 quads /
  2,429,580 verts, mesh tests 22 → 26).

### Scans, remesh and the live loop (`app/app.blood`, `materials.blood`, `shots.blood`)

- `RegionState.clip` holds the clip the current resources were built with. `build_region_resources`
  takes the resolved `ClipRegion` and passes it to: `collect_emissive_into` (emissive candidates
  only inside the clip; no uploads of lights from cut-away blocks), `scan_water_metal_rules_clip`
  (water/metal counts + water level follow the clip), `scan_shots_into` (Find-a-shot stats and
  camera clearance ignore clipped-out blocks) and `scan_state_counts_clip` (Materials inventory
  counts only inside the clip); all keep their unclipped fast paths and old wrapper signatures.
  Parallel meshing workers call `mesh_chunk_at_clip` with `clip_to_mesh(clip)`.
- Clip changes rebuild scans + meshes + GPU upload **without re-decoding chunks** via
  `remesh_region(..., rules, clip)` (same path as material-rule changes; camera/look/time stay
  untouched). The loop compares `q.clip_region()` with `rs.clip` every frame and remeshes when
  they differ and no drag is active (`orbit_drag` / slider drag / dock slider), so Studio slider
  drags stay responsive and apply on mouse up; clicks (toggle, shape cycle, Center on pivot),
  recipes, shot pivots (when pivot-following) and `--clip` apply immediately. Log line:
  `clip: enabled cylinder r=24 center=(499.3,899.8) y=[54..98], 15 chunks (14 meshed), 18626
  quads (157 ms)` (also printed at load when a clip is active; `clip: off, 121 chunks, 889845
  quads (530 ms)` when toggled off). Remesh times at radius 5 (CardyCraft, 121 loaded chunks):
  enable r=24 123–240 ms, r=36 82–114 ms, box 28×22 66–73 ms, disable (full world) 433–540 ms.
  Batch render (`--batch` / in-app batch) remeshes per recipe when the recipe changes the clip
  (diorama_card on, then off for the next recipe).
- Recipe `diorama_card`: clip enabled, cylinder r=24 around the pivot, bottom −14, top +30;
  camera tuned to elev 22 / distance 68 / az 41.25 / fov 45 so the whole island (compound +
  cut spruce) floats with margins. Every other recipe disables the clip (`recipe_base` fields).
  `set_look` does not touch the clip (preset switches keep it); `reset_all_settings` /
  "Reset all settings" resets it to off/cylinder/26/−14/+34; `apply_shot` re-centers a
  pivot-following clip; `Center on pivot` re-enables pivot-following.
- CLI: `--clip cylinder,R` / `--clip box,HW,HD`, `--clip-y BOT,TOP`, `--clip-center X,Z`,
  `--no-clip` (see Flags; bad syntax or missing `--world` exits 2). Precedence: `--clip` >
  recipe > settings.json > off; `--no-clip` forces off. `--no-settings` skips persistence.

### Studio UI (Camera tab → Clip region)

- Section `Clip region` (control IDs 200+, section 13): `Clip region` toggle, `Shape` cycle
  `Cylinder | Box`, `Radius` 8..120 b (cylinder) or `Half width` + `Half depth` 8..120 b
  (box), `Bottom offset` −80..0 b, `Top offset` 0..120 b, `Center on pivot` button and a `Clip`
  info row showing the cached summary (`q.clip_label`, rebuilt only on discrete changes / drag
  end — no per-frame string building). Slider drags update the knob/value live and apply the
  world rebuild on mouse up (`clip_drag_end` in `on_event` MouseUp / Esc / focus loss); double
  click resets a slider to defaults (radius 26 / 28 / 22 / −14 / 34) and marks dirty;
  toggle/cycle/button clicks mark dirty, bump `settings_rev` and refresh the label at once.
- Settings: `clip_enabled`, `clip_shape`, `clip_radius`, `clip_half_w`, `clip_half_d`,
  `clip_bottom_off`, `clip_top_off` persisted in `%LOCALAPPDATA%\Voxel\settings.json` (fresh
  install default off; verified round-trip: `--clip cylinder,30 --clip-y -10,20` saved, next run
  restored `clip: enabled cylinder r=30 center=(499.3,899.8) y=[58..88], 20 chunks (20 meshed),
  32569 quads (111 ms)`; `--no-clip` forced off; `--no-settings` left settings.json
  byte-identical). Clip center is
  not persisted — it re-resolves on the pivot at start.

### Verification (CardyCraft — "Christmas Island", radius 5 unless noted, RTX 3060 Laptop)

- **Tests:** `blood test mesh app` 120 passed (26 mesh = 22 + 4 clip tests: predicate/chunk
  intersect; cylinder cut walls sealed 2×2×3 prism with full AO on cut faces; Y-range bottom/top
  cut faces + box extents; fully-outside chunk empty + cross-chunk cut face + overrides
  combined); 94 app tests (+5: clip model helpers/describe/to-mesh; `--clip`/`--clip-y`/
  `--clip-center` parsing; recipe clip values + Studio rows/controls/sliders/drag-end/reset/
  center/shot follow; settings round-trip/normalization; clip-aware emissive/water-metal/state
  inventory/Find-a-shot scans). Whole workspace: **197 passed, 0 failed** (was 188). `blood check
  mesh gpu app` ok; `blood lint mesh gpu app` 0 findings; workspace build ok.
- **Smoke:** `--frames 60` exit 0 without clip (radius 3: 363,090 quads, 132.8 fps) and with
  `--recipe diorama_card` (18,626 quads, 14 meshes, 477.1 fps); `--no-clip` + recipe restores
  full geometry; `--demo mesh` / `--demo gradient` exit 0; `VX_D3D12_DEBUG=1 --frames 20` with
  clip: exit 0, zero stderr lines; `--camera fly` still with clip exit 0; `--mat` snow-emissive
  box rule + clip: `lights: 29 emissive blocks (snow x25, soul_lantern x4)`, clip remains
  `18,626 quads`; `--clip` bad syntax / missing `--world` exit 2; `--clip-center 500,900`
  log `center=(500,900) y=[60..80], 11 chunks (9 meshed)`.
- **Scripted Studio test** (`target\m17-ui-test.ps1`, `PostMessage`, `--no-settings --studio
  --recipe diorama_card`, 1280×760 window at (80,60), 1264×721 client): Camera tab → toggle
  OFF → toggle ON → radius click → shape Box; log:
  `clip: off, 121 chunks, 889845 quads (540 ms)`,
  `clip: enabled cylinder r=24 ... 15 chunks (14 meshed), 18626 quads (123 ms)`,
  `clip: enabled cylinder r=36 ... 28 chunks (25 meshed), 54775 quads (82 ms)`,
  `clip: enabled box 28x22 ... 16 chunks (16 meshed), 30235 quads (66 ms)`;
  F9 saved `voxel-christmas-island-diorama-white-20261223-192748.png` (1280×720, 30 ms);
  WM_CLOSE exit 0; no leftover `voxel` processes.
- **Memory:** 20 s idle in Studio Camera tab with clip on: private bytes 321.6 → 316.5 MB
  (flat from 5 s on; `--no-settings`, 121 chunks loaded, 18,626 quads). 3× clip toggle
  OFF/ON in Studio (6 remeshes): 329.5 MB start → 469.3 / 473.6 / 470.4 / 471.1 / 468.7 / 470.4
  MB across the cycles (bounded, flat) → 345.3 MB after 3 s settle; exit 0, zero stderr.
- **No-clip still:** `--preset diorama_white --elev 24 --filter natural --aspect 1:1 --size
  2048x2048 --clock 2.0` (no clip) vs the old `captures\still-diorama-card.png`: mean abs diff
  2.54/255 (5.1 % pixels > 8; animated particles/clock), radius-4 geometry 607,395 quads /
  2,429,580 verts identical to the documented baseline.
- **Batch:** `--batch captures\m17-batch --batch-size 640x360 --batch-recipes
  diorama_card,ocean_view --headless` → clip on remesh 77 ms, `1-diorama_card.png`; clip off
  remesh 191 ms, `6-ocean_view.png`; `batch done: 2 files in 307 ms`, exit 0.

### Captures (`captures\`)

- `m17-diorama-floating.png` — 1536×1536 `--recipe diorama_card --no-settings --radius 5
  --clock 2.0`: the money shot — a floating cut-out island on studio white: the compound sits
  mid-island, a cut spruce on the right, the cylindrical cut edge (snow/dirt strata cliff) and
  mist cloud sea fill the base, gallery border + `credits`/`logo` placeholders; no terrain to
  the frame edge.
- `m17-diorama-floating-pt.png` — same recipe at 1024×1024 `--renderer pathtrace --pt-samples
  32`: path-traced floating island with crisp cut walls (snow/dirt/stone strata), no mist
  (backdrop is flat white), soft sun shadows (PT has no mist band parity).
- `m17-clip-golden.png` — 1600×900 `--preset golden_hour --time 17.8 --azimuth 184 --elev 16
  --clip cylinder,24 --clip-y -16,40`: clip working in a normal look — backlit floating disc
  against the sunset sky with visible cut walls, god rays, flare and snow; no horizon terrain.
- `m17-clip-box.png` — 1600×900 `--preset clean_daylight --camera iso --clip box,28,22
  --clip-y -12,30`: box-shaped cut in an ortho isometric still — square island block with cut
  dirt/stone strata walls, a cut underground water channel at the front face, trees complete.
- `m17-ui-clip.png` — live Studio Camera tab (1280×760 window capture, CopyFromScreen):
  `Clip region` section with On toggle, Shape `Cylinder`, Radius `24 b`, Bottom offset `-14 b`,
  Top offset `30 b`, `Center on pivot`, `Clip cylinder r=24 center=(499.3,899.8) y=[54..98]`;
  the viewport shows the floating cut island on studio white with mist below.
- `m17-ui-clip-box.png` (bonus) — same session after dragging Radius to 36 b and cycling Shape to
  `Box`: `box 28x22 ... y=[54..98]`, viewport shows the box cut (more of the spruce grove inside).
- `m17-ui-clip-radius.png` (bonus) — after the radius slider click (r=36, 28 intersecting chunks).

### Known gaps

- Hard cut edges only: no soft feather/dither at the cut, no per-face cut textures (cut faces
  reuse the block's textures, so terrain strata show the block materials), no outline/gizmo in
  the viewport (the cut is visible directly), no drag-to-move clip center (use
  `--clip-center` or `Center on pivot`), no "frame clip region" / "fit clip region to frame" /
  "copy region from selected bounds" helpers yet (P1).
- Single region only (one cylinder or box); no column-only / multi-region presets; no live
  resizing preview while dragging (the world re-cuts on mouse up; knob/info label update as
  documented). Clip center is not persisted; Y offsets are relative to the orbit pivot Y.
- Clip slider drags do not remesh until mouse up (future frames during a long drag show the old
  cut); toggling clip off rebuilds the whole region (~0.4–0.55 s at radius 5, synchronous).
- Find-a-shot candidates and the Materials state inventory are rescanned only with the clip
  active at initial load (toggling the clip later does not refresh those lists); light
  candidates respect the clip at every remesh.
- Path-traced stills have no mist band/cloud sea, so the diorama card's cloud sea is raster-only
  (PT shows a clean floating island on flat white); the batch queue remeshes per recipe, adding
  ~2 remeshes (~0.1–0.5 s) for a full 7-recipe batch; cut trees can leave canopy slices at the
  boundary (e.g. if a trunk sits just outside the radius its inner branches may remain).

## Material overrides (M15)

Per-block / per-zone overrides of material class, texture, tint and light, applied at mesh time
and in the app's light / water / metal scans — **without touching `mcdata`** (the tables stay the
base; rules refine them per block).

### Rule model (`app/materials.blood`)

- `MaterialRule { id, enabled, selector, scope_kind, sx/sy/sz, x0..z1, seed_x/y/z,
  connected_name, positions: Vec<MatPos>, class, texture, tint_r/g/b, em_color_r/g/b, em_power,
  em_intensity, em_radius }`.
- **Selector**: block name or small glob — exact `minecraft:lantern`, `prefix*`, `*suffix`,
  `*contains*`, `*`, multiple `*` allowed (`blue*glass`). Compared on the stripped, lowercased
  block path (namespace `ns:` and state suffix `[...`/`|...`/`{...` removed), ASCII
  case-insensitive: `minecraft:Blue_Stained_Glass` matches `blue_stained_glass`.
- **Scope** (`ScopeKind`): `World` (every block of that state), `Single { x,y,z }`, `Box`
  (inclusive axis-aligned `x0..x1, y0..y1, z0..z1`, normalized to min/max at load), `Connected
  { seed_x/y/z, connected_name, positions }` — an explicit, sorted, deduplicated position list
  captured at pick/CLI-resolve time by a 6-neighbour breadth-first flood fill over the loaded
  chunks from the seed, following **only blocks whose registry state name equals the seed's**
  (so only the connected blue-glass cluster becomes water; identical glass elsewhere stays
  glass), capped at `MAT_CONNECTED_CAP = 100_000` blocks. Positions outside the currently
  loaded region simply never match; a resolved rule keeps its captured list (no re-flood on
  region reload).
- **Ordering**: rules are evaluated in order; a later matching rule overrides an earlier one for
  the same aspect (class / texture / tint / light parameter); an aspect a rule leaves unset is
  kept. `class=auto` = "no class change" (does not reset an earlier rule's class).
- **MaterialClass → mesher** (`mesh.MCLASS_*` via `compile_material_overrides`):
  - `Auto` — no classification change.
  - `Water` — translucent + `VERTEX_WATER`, not opaque, cutout cleared, untinted quads get the
    water colormap tint (`tint_kind` forced to water); synthetic cull group `MAT_GROUP_WATER`.
  - `Glass`, `Ice` — translucent, not water (clears `VERTEX_WATER`), cutout cleared; shared
    synthetic cull group `MAT_GROUP_GLASS`.
  - `Emissive` / `Metal` / `Foliage` — sets `VERTEX_EMISSIVE` / `VERTEX_METAL` / `VERTEX_LEAF`
    on non-translucent quads (each clears the other two flags; translucent quads never carry
    them).
  - `Snow`, `Stone` — forced solid: non-translucent, non-water; opaque again when the baked
    model is a full 0..1 cube (`StateMesh.full_cube`).
- **Texture override**: layer name normalized to the bank form (`minecraft:water_still` →
  `block/water_still`; bare names get `block/`); every rule's texture is added to the
  `TextureBank` before baking (`mesh.bake_registry_with_textures`, appended after the model
  textures so existing layer indices stay stable); a name that still is not in the bank (layer
  0) is ignored.
- **Tint override**: `tint_r/g/b` is a **multiplier** (0,0,0 = no override); when on, each
  component is clamped 0.05..4 (a non-positive component counts as 1.0) and multiplied into the
  packed sRGB vertex tint (`mesh.mat_tint_mul_packed`), clamped to 255 — so for an untinted
  texture a factor 0.5 is ≈ 0.22 in linear light (UI range 0.2..2.0×).
- **Light override** (`em_*`, light-only rules can be `class=auto`): evaluated in
  `material_light_for` — base spec from `mcdata.emissive_for`, or defaults (warm white
  `1.0, 0.82, 0.58`, power 1.0, radius 10) when a rule makes a non-emissive block emissive with
  `class Emissive`; `Water/Glass/Ice/Snow/Stone` switch an emitter off; `em_color_*` (any > 0)
  replaces the colour, `em_radius` (> 0) the radius, `em_power` (> 0) the base-power multiplier,
  `em_intensity` (> 0) the local-light multiplier. Final local light intensity =
  `base_power × em_power × em_intensity × LIGHT_INTENSITY_SCALE (0.50)`; a lantern (power 3.2,
  radius 12) at `intensity=4, radius=26` is 4× brighter with a 26-block pool.
- **Water / metal scan** (`scan_water_metal_rules`): a Water-class block counts as water (so a
  glass-as-water pond raises the caustics `water_level`), Metal as metal, and
  Glass/Ice/Snow/Stone/Emissive/Foliage switch the block's water/metal classification off.
  Other blocks keep the base `mesh.name_is_water` / `name_is_metal` kind.
- **Persistence**: `%LOCALAPPDATA%\Voxel\materials.json` (`{ "version": 1, "rules": [...] }`
  via `std.json`; enums in `snake_case`). Global (not per world/save): selectors match state
  names and scopes carry world positions, so rules apply to whatever region is loaded. Missing /
  unreadable / corrupt / wrong-typed documents load as `[]`; valid ones are normalized (clamps,
  box corner order, sorted + deduped positions, dropped empty selectors, repaired ids).
  Saved on every rule change (when the remesh runs) and on exit; skipped with `--no-settings`
  (no load, no save — deterministic captures). `Clear all rules` removes every rule.
- **CLI `--mat RULE`**: repeatable, world mode only, parsed by `parse_material_rule_arg`; see
  the flag description above. CLI rules are appended after persisted rules; connected seeds are
  flood-filled after the initial chunk decode and before the first scan/bake/mesh; a connected
  CLI rule whose seed has no block exits 2 (`--mat: connected rule for '…' found no block at
  seed (x, y, z)`); syntax errors exit 2 with the message.

### Mesher mechanics (`mesh/overrides.blood`, `mesh/mesher.blood`)

- `mesh.MatOverrides { rules: Vec<MatOverrideRule>, state_start, flat }` is bound once per build
  with `MatOverrides.bind(table)`: for each state id, the indices of rules whose selector matches
  that state's name (in rule order) are flattened into `flat[state_start[s]..state_start[s+1]]`.
  States with no bound rules take the unchanged fast path (`ov_on` is false when there are no
  rules, so the no-rule pipeline has zero override work).
- `mesh_chunk` / `mesh_chunk_at` keep their signatures (empty override set);
  `mesh_chunk_ov` / `mesh_chunk_at_ov` take `view MatOverrides` (the app's parallel mesher
  closure captures it like the table/tint views).
- Per section, the neighbor-info grid (bit 0 opaque, bit 1 translucent, bit 2 cutout, bits 8+
  cull group) is filled with **effective** info when overrides are active: cells of rule-touched
  states call `mat_eval_block` and `mat_info_from_eval`; a uniform section whose state is touched
  builds a full 4096-cell effective grid instead of the constant fast path. Cross-section /
  cross-chunk neighbor queries (`neighbor_info`) resolve out-of-section states through
  `mat_effective_info(ov, table, state_id, base_info, wx, wy, wz)`, so a block turned translucent
  stops culling opaque neighbours even across chunk borders, and AO samples the effective grid.
- In the emit loop each block of a touched state evaluates its effective classification
  (`MatEval`: translucency, water flag, opaque-like, clear-cutout, emissive/leaf/metal flags,
  water class, cull group, texture layer, tint multiplier). Quads of translucent overrides go to
  the translucent `MeshBuffers` with `VERTEX_TRANSLUCENT | VERTEX_WATER` (Water) or
  `VERTEX_TRANSLUCENT` (Glass/Ice); texture overrides swap the quad layer; tint overrides
  multiply the packed tint; `StateMesh` gained `full_cube` and precomputed
  `water/emissive/leaf/metal` booleans so the hot loop no longer re-scans names per block.
- Emissive surface gain is still the global `emissive_gain` (`VERTEX_EMISSIVE` only carries the
  flag) — a per-block surface gain would need new vertex data and is a known gap; the rule's
  colour/power/intensity only drive the local light pool.

### Light scan, water level and state inventory (`app.blood`)

- `collect_emissive_into(set, coords, registry, pivot, cands, rules)` resolves per-state scan
  flags once (`rule_light_scan_flags`: `touched` = any enabled rule matches the name, `possible`
  = base emissive or a matching rule with class Emissive). Untouched states keep the original
  fast path; touched states evaluate `material_light_for` per block (candidate position =
  block centre + 0.5, intensity = `power × 0.50`, radius/colour from the rule). The load
  report's `lights:` line now lists rule-made emitters by block path (e.g.
  `gold_block x12`, `blue_glazed_terracotta x398`).
- `scan_water_metal_rules` counts rule water/metal classes as described above; `water:` line /
  `water_level` follow.
- `scan_state_counts` sums placed blocks **per block name** across all property/state ids
  (e.g. every `minecraft:snow` layer state under `snow`), sorted by count desc then name, with a
  preformatted `label` (`blue_stained_glass · 37`, trimmed to 32 bytes) — built once per load.

### Applying rules (remesh path in `app.blood`)

- `load_region` = `reset_region_runtime` → decode chunks → `resolve_material_rules` →
  `build_region_resources(full=true)`; `build_region_resources` runs the emissive/water/metal
  scans, (full only) Find-a-shot + state inventory + texture list, bakes with
  `bake_registry_with_textures(pack, registry, extra_material_textures(rules))`, compiles
  `rs.mat_ov = compile_material_overrides(rules, table)`, uploads the texture array, meshes all
  chunks with `mesh_chunk_at_ov` in parallel and uploads.
- Any rule change sets `q.mat_dirty`; the render loop then calls `remesh_region` — **no chunk
  re-decode**: destroys old GPU meshes/texture array, clears/reuses buffers, rescans
  lights/water/metal, re-bakes, re-meshes, re-uploads (camera / look / time untouched), prints
  `materials: applied N rules, remeshed in X ms (Q quads, T trans quads, E emissive, water Y L)`,
  saves `materials.json`, and marks the Studio info dirty. Streaming reloads reuse the current
  rule list (already-resolved connected positions are kept). Timings (CardyCraft radius 5,
  121 chunks): one rule remesh 584–742 ms (vs 529–740 ms full load); unmodified load mesh
  28–32 ms, with rules 27–33 ms.
- Picking: `camera_pick_ray` (camera.blood, pure, matches `camera_view_proj_fov` exactly:
  Orbit/Fly perspective from the eye, Iso parallel from the ortho plane) → `raycast_blocks`
  (Amanatides–Woo voxel DDA over `ChunkSet.state_at`, first existing non-air state) →
  `apply_material_pick` (Single = block under cursor; Connected = flood fill of that state;
  Box = corner A then B; Pick block = select state only; a miss keeps the mode armed and toasts;
  Esc cancels).

### Studio → Materials tab

- Inventory rows (`RK_MATSTATE`, 8 per page, page label `1/13 · 99 states`, `‹ Prev`/`Next ›`
  when more than one page; selected row = accent hairline). Clicking selects the state; if an
  exact (wildcard-free) rule for that state exists it becomes the edited rule, otherwise the
  editor shows defaults and the first control change creates one. `Pick block` arms a viewport
  pick that selects any block's state (even outside the visible page).
- Editor rows: `Editing` (state path), Class cycle, Texture cycle (Auto → every valid bank
  layer → Auto, short names), Tint R/G/B sliders (0.2..2.0×; first change seeds 1,1,1; dragging
  all back to 1.0× clears the tint override), Makes emissive toggle (class Emissive ↔ Auto),
  Light intensity (0.25..8×, 1.0× = unset), Light radius (0..32 b, 0 = table default, integer),
  Light colour cycle (Auto / Warm / Cool white / Cyan / Orange / Red / Violet).
- Scope: `World | Single / Connected | Box` 2×2 buttons — `World` immediately switches the
  edited rule to World; `Single` / `Connected` / `Box` arm the viewport pick (toast + `Pick`
  hint row, Esc cancels; the armed button is highlighted). A completed pick writes the scope
  (Single position; Connected seed + sorted positions; Box min/max corners) into the rule for
  the picked state (Single/Connected select the picked state; Box keeps the state being edited).
  Summary row (`Scope`): `World (all granite)`, `Single (x, y, z)`, `Connected · 3 blocks
  (seed 506, 68, 903)`, `Box (x0, y0, z0)–(x1, y1, z1)`.
- Rules list: up to 10 rule rows (`RK_MATRULE`): summary (`granite → Water · World · tex · t…`,
  `cobblestone_wall · Connected(3) · light ×4`, trimmed to 38 bytes), `On`/`Off` toggle zone
  (right 24..56 px) and `×` delete zone (right 24 px); clicking the row selects the rule and its
  state for editing. `Rules` info row shows `1/2 rules enabled` / `No material rules`;
  `Clear all rules` button deletes everything. Clicking a scope button, rule row or enabling/
  toggling triggers the remesh + save line; `mat_dirty` is drained in the render loop before the
  frame is drawn.
- Interaction details: left clicks in the viewport only reach the pick path while a pick mode is
  armed; clicks on rail/panel are consumed by the Studio shell first; the rail has 8 items
  (`studio_rail_item(lo, 7)` = Materials). All displayed Materials strings are preformatted in
  `refresh_material_view` on state change (inventory labels, page label, scope summary, rule
  summaries, counts) and all per-frame drawing uses static or precomputed strings — no per-frame
  allocations.

### Verification (CardyCraft, radius 5 unless noted, RTX 3060 Laptop)

- **Tests**: `blood test mesh gpu app` → 110 passed, 0 failed (22 mesh incl. 9 new override
  tests; 88 app incl. 10 new materials tests: class mapping/presets/normalization, name/scope/
  order, JSON round-trip + corrupt/partial + id repair, `--mat` parser valid/errors,
  flood-fill clusters/cap/stop-on-other-state/connected resolve, light evaluation + scan
  integration, water-metal class scan, state inventory aggregation, `camera_pick_ray` +
  `raycast_blocks` DDA, Studio editor flow + rows/pager, `apply_material_pick` single/connected/
  box/pick-block). `blood check mesh gpu app` ok; `blood lint mesh gpu app` → 0 findings.
  Workspace-wide `blood test` includes the other agent's WIP `anvil/` package — see report.
- **Smoke**: `--frames 60` exit 0 (60 frames in 0.57 s, 889,845 quads, 6,920 trans quads,
  13,153 water, 1,213 metal, 974 emissive, 118 layers); `VX_D3D12_DEBUG=1 --frames 20` with a
  texture/tint rule: exit 0, no debug-layer output; `--demo mesh` / `--demo gradient` exit 0;
  `--help` lists `--mat`; bad `--mat` syntax → exit 2 with message; `--mat` without `--world` →
  exit 2; connected seed with no block → exit 2 after the load log.
- **CLI rule end-to-end** (`--mat "blue_stained_glass:class=water,scope=connected,at=-196,273,688"`
  at `--center-chunk -16 48`, the glass dome of the Winter Wonderland build): connected fill =
  **647 blocks** (largest blue-stained-glass cluster; 5 other clusters of 22/22/19/11/11 blocks
  stay glass), `water:` 13,148 → 13,795 blocks, `water level Y` 72 → **274** (the glass-water
  roof raises the caustics level), trans quads 13,863 → 14,111, load mesh 28–30 ms,
  `materials: 1 rules loaded (1 enabled, 1 mesh overrides)`.
- **Persistence**: edited a rule live in Studio without `--no-settings` → `materials.json`
  written (`{"version":1,"rules":[{"id":1,...,"selector":"minecraft:granite","scope_kind":"world",
  "class":"water",...}]}`); a second run loaded it (`materials: 1 rules loaded (1 enabled,
  1 mesh overrides)`, water 13,153 → 70,352 blocks, quads 889,845 → 946,979, 106 translucent
  meshes, exit 0). Backups of the profile files were restored afterwards.
- **Memory**: idle world mode (radius 5) private bytes flat at **394.4 MB** for 22 s
  (t=0,2,…,22 all 394.4); 4 repeated live rule applies (granite class Water → Glass → Ice →
  Emissive, each a full remesh): 392.4 MB → 410.1 / 410.9 / 411.9 / 409.5 MB → **388.6 MB**
  after 4 s settle (bounded, no growth per apply); remesh 608–709 ms each; exit 0.
- **No-rules still**: `--radius 4 --size 1920x1080 --clock 2.0` golden-hour render is visually
  identical to the old `captures\still-golden.png` (mean abs diff 7.8/255, 22 % pixels > 8 —
  animated particles/grain/clouds differ because the old capture had no fixed clock); no-rule
  meshing goes through the same `mesh_chunk` implementation with `ov_on = false`, and all
  pre-existing mesh tests (exact flags/quads/counts) still pass.
- **Scripted Studio test** (PowerShell `PostMessage`, 1280×720, `--no-settings --studio`):
  open Materials tab → select `granite · 57199` → Class cycle (`Water`) → Texture cycle
  (`bedrock`) → Tint R slider (0.62×) → scroll → `Connected` + viewport click at (700, 470)
  (picked `cobblestone_wall` at (506, 68, 903), **3 blocks**) → `World` → toggle rule 0 off →
  delete rule 0 → scroll → `Clear all rules`. Eight remesh lines: 7× `materials: applied 1/2
  rules, remeshed in 584–641 ms (946,979 quads, 12,144 trans quads)` + final `applied 0 rules,
  remeshed in 551 ms (889,845 quads, 6,920 trans quads)` back to baseline. F9 saved
  3840×2160 (385 ms); app alive after F9; `WM_CLOSE` → exit 0; no leftover processes.

### Captures (`captures\`)

- `m15-lamp-base.png` — reference, no rules: `--preset starry_night --elev 16` at the player
  pivot (the hut garden with soul lanterns).
- `m15-lamp-boost.png` — same view + `--mat "soul_lantern:intensity=4,radius=26,
  color=1,0.62,0.28,scope=single,at=498,71,897"`: that one soul lantern casts a large **warm**
  pool over the hut while the other identical soul lanterns stay dim cool-cyan.
- `m15-water-glass.png` — `--preset blue_hour --center-chunk -16 48 --fly -160 340 688` +
  `--mat "blue_stained_glass:class=water,scope=connected,at=-196,273,688"`: the 647-block
  connected blue-stained-glass cluster of the glass dome renders as glossy deep-navy water
  (water shader, refracting/absorbing through the shell) while the five untouched
  blue-stained-glass clusters (22/22/19/11/11 blocks) and panes stay light-blue glass.
- `m15-water-glass-tex.png` — same view with `texture=minecraft:water_still,tint=0.7,0.9,1.2`
  added (texture layer + tint override on top of the water class).
- `m15-emissive-override.png` — `--preset starry_night --elev 16` +
  `--mat "snow:class=emissive,intensity=0.8,radius=9,color=1,0.72,0.4,scope=box,
  x0=510,y0=68,z0=893,x1=514,y1=68,z1=897"`: a 5×5 snow patch in front of the hut becomes
  emissive and casts a warm light pool (`snow x25` in the lights line; `VERTEX_EMISSIVE` surface
  glow + local lights).
- `m15-texture-swap.png` — `--preset golden_hour --elev 16` + `--mat "snow:class=stone,
  texture=minecraft:gold_block,tint=1.0,0.85,0.5,scope=box,x0=506,y0=68,z0=890,x1=522,y1=68,
  z1=902"`: the box of snow ground becomes opaque gold-block-textured, warm-tinted tiles.
- `m15-ui-materials.png` — live window, Studio → Materials tab (8-tab rail with `M`, Block
  states list `deepslate · 1562207` … `andesite · 48481`, `1/13 · 99 states`, `Pick block`,
  Override: Editing/Class/Texture/Tint R/G/B/Makes emissive, scrolled view).
- `m15-ui-picked.png` — after live edits on `granite · 57199`: Class `Water`, Texture
  `bedrock`, Tint R `0.62×` (three remesh lines, 3×3 granite now renders as water).
- `m15-ui-connected.png` — scrolled to Scope after a viewport `Connected` pick: `Editing
  cobblestone_wall`, Scope `Connected · 3 blocks (seed 506, 68, 903)`, Connected button
  highlighted, `Pick —`.
- `m15-ui-rules.png` — scrolled to Rules: two rule rows (`granite → Water · World · tex · t…`
  On and `cobblestone_wall · World (off)` Off/×), `1/2 rules enabled`, `Clear all rules`.

### Known gaps

- Emissive surface gain is not per block: `VERTEX_EMISSIVE` is a flag and the world shader uses
  the global `emissive_gain × EMISSIVE_SURFACE_GAIN`, so an `Emissive` rule glows at the same
  albedo-scaled surface brightness as table-emissive blocks; `em_power` / `em_intensity` /
  `em_color` only tune the local light pool (a per-block gain needs new vertex data / packing).
- A water-class plane over empty air (e.g. the glass dome roof) reads very dark: the water
  shader's depth-based absorption sees the far background through it (expected absorption, not
  a bug); place water over nearby geometry for bright refraction.
- Water/metal classification follows classes only for the scan; a rule's texture/tint never
  changes the water level. The water level stays a global max water top (one glass-water pond
  above real water raises caustics everywhere below it).
- Overridden translucent blocks use synthetic cull groups (`0xFFF0` water / `0xFFF1` glass): an
  overridden block adjacent to a native water/glass block draws the shared face twice (harmless
  double blend); overridden blocks cull among themselves.
- No brush/freehand painting (Single / Box / Connected / World only); box picks use two single
  block clicks (no drag); Connected capture is capped at 100,000 positions and follows exact
  state *name* (a seed's different property state is still the same block name).
- Rules are global (`%LOCALAPPDATA%\Voxel\materials.json`), not stored per world or in scenes;
  no undo; no named rule presets; the rules list shows at most 10 rows in the panel (all rules
  still apply); texture cycle walks every bank layer (no search/picker); picking uses the live
  camera aspect and ignores the frame-guide crop.
- `--mat` parsing: `scope=box` accepts `box=x0,y0,z0,x1,y1,z1` or the six `x0..z1` keys; no
  quoted/escaped selectors; numeric keys are non-negative (positions via `at`/`box` accept
  negatives); unknown JSON enum values invalidate the whole `materials.json` (falls back to no
  rules rather than skipping the bad rule).
- Light candidate selection is unchanged (nearest 64 of 512 uploaded per frame): a world-scope
  rule that makes hundreds of blocks emissive near the camera can push distant lanterns out of
  the 64 uploaded lights.

## Camera paths & timeline + animation export (M18)

Keyframed camera paths with spline interpolation, easing, live preview playback, a Studio
timeline section, and image-sequence / MP4 (ffmpeg) export — in-app and headless from the CLI.

### Model (`app/timeline.blood`, pure, tested)

- `CameraKey { time_s, eye, target, fov_deg }` (`Copy`), `CameraPose { eye, target, fov_deg }`,
  `CameraPath { keys: Vec<CameraKey>, duration_s, easing: PathEase }`; `PathEase { Linear, Smooth }`
  (default `Smooth`). Keys are kept sorted by time (upsert replaces a key within 1 ms, new keys are
  inserted in order; cap `PATH_MAX_KEYS = 32`). Duration slider 2..120 s, default 12 s. 1 key = a
  static pose; 2+ keys = motion.
- **Sampling** (`sample_path(path, t)` / `sample_keys(keys, duration, easing, t)`): `t` is clamped
  to `[0, duration]`; times before the first key / after the last key hold the first / last pose.
  1 key: constant. 2 keys: linear lerp of eye/target/fov. 3+ keys: **uniform Catmull-Rom** on
  eye and target separately with the first/last keys duplicated as phantom neighbours (so the
  curve passes exactly through every key; fov is lerped between the two segment keys). Each
  segment's local parameter `u` is run through `ease_param`: Linear = `u`, Smooth = smoothstep
  `u*u*(3 - 2u)` (zero velocity at every key, so there are no jumps at key times regardless of
  segment lengths; Linear is position-continuous and velocity-continuous when adjacent segments
  have equal duration). The dense sweeps and midpoint values are pinned in `app_tests.blood`.
- **Pose -> projection**: `path_view_proj(pose, aspect)` = `mat4_look_at(eye, target, up)` ×
  `mat4_perspective(fov_rad_from_deg(pose.fov_deg), aspect, 0.1, 500)` (same parameterization as
  `orbit_view_proj_fov`); `path_still_view_proj(pose, w, h)` uses `still_view_proj` (vertical FOV
  preserved, aspect W/H). Up is always +Y (no roll).
- **Capture** (`capture_key(q)`): Orbit → eye = `orbit_eye(pivot, azimuth, elevation_deg,
  distance)`, target = pivot; Fly → eye = `fly_pos`, target = `fly_pos + fly_forward(yaw, pitch)
  * 24`; Iso → eye = `orbit_eye(...)` (the shader eye at `distance`), target = pivot; `fov =
  q.fov_deg`; `time_s = playhead` (clamped).
- **Playback / preview on QuickState** (`q.path`, `path_playing`, `path_playhead_s`,
  `path_preview`, cached `path_keys_txt` / `path_chip_txt`): `playhead` advances by `dt_s` while
  playing and **loops** (wraps at duration). `Play` sets `path_playing + path_preview`; pausing
  stops playback and turns Preview off so the camera returns to the user's interactive
  orbit/fly/iso state; `Preview path` keeps the sampled pose driving the camera while paused so
  scrubbing the Playhead slider previews the shot (scrubbing pauses + turns Preview on). **q's
  orbit/fly/iso/fov fields are never overwritten** — sampling only feeds `path_pose_if_active()`,
  which `app.blood` uses for the live `view_proj`/eye/DOF focus and `render_current_still` uses
  for stills while active; `light_vp`, shadow anchor and region streaming stay pivot-based.
  Path state is **in-memory only** (not written to settings.json; path keys are rebuilt via
  Studio / `--path-keys` on a fresh launch — no `path.json` yet).
- **HUD**: while the path has keys, `draw_path_overlay` adds a `Path 3.2s / 12.0s` chip below the
  camera chip (accent hairline + dot while live) and a bottom-center timeline pill (track, accent
  fill to the playhead, key ticks, playhead knob). Text is slot-cached (`path_refresh_cache`,
  rebuilt only when the rounded playhead/duration/key count changes), so idle/playback frames
  stay allocation-free.

### Studio UI — Camera tab → `Camera path & animation`

Placed right below the `Camera` section (fully visible at 1264×721 without scrolling):

| Row | Control |
|---|---|
| `Keys` | info: `0 keys` / `1 key` / `3 keys` (cached) |
| `Add key here` \| `Remove last` | buttons: capture the live camera at the playhead (add/replace, sorted); remove the latest key (stops playback/preview when empty) |
| `Clear path` \| `Play / Pause` | clear all keys + reset playhead; toggle looping playback (accent hairline while playing) |
| `Easing` | cycle `Smooth` (default) ↔ `Linear` (accent hairline on Linear) |
| `Duration` | slider 2..120 s, whole seconds (default 12); shrinking clamps the playhead |
| `Playhead` | slider 0..duration (track fraction × duration); dragging pauses playback and turns Preview on |
| `Preview path` | toggle: sampled pose at the playhead drives the live camera / stills while paused (turning it off also stops playback) |
| `FPS` | cycle 12 / 24 / 30 / 60 (default 24; accent hairline when not 24) |
| `Render animation` | primary button: queues `round(duration × fps)` frames through the still pipeline into `<out>/anim-<stamp>/frame-0001.<ext>…`, then encodes `<out>/anim-<stamp>.mp4` via ffmpeg |
| `Output` | two-line info: frames folder of the current/last animation |
| `Last animation` | two-line info: e.g. `anim-20261223-201240.mp4 (36f @ 12 fps)` (or `N frames, no video`) |

- **Workflow**: set the playhead (or scrub) → toggle `Preview path` off → move the camera (any
  mode: drag, wheel, sliders, Home, Fly) → `Add key here` / `K` at the new playhead → repeat →
  `Play / Pause` / `L` to preview, or press Play before `Render animation`.
- **In-app animation queue** (`QuickState.anim_*`, drained by the app loop): one frame per UI
  frame after present through `anim_render_next` (shared with the CLI): the path pose at `t =
  frame / fps` is staged as the camera (saved/restored around the render, interactive state and
  playhead untouched), the nearest-64 emissive lights are picked for the pose eye, the frame is
  rendered with the current output size (`--size` / aspect default), format (PNG/JPG/WebP),
  renderer (raster or DXR path tracing with PT samples/bounces), accumulation samples, template,
  credits/logo/transparent settings, and saved as `frame-NNNN.<ext>`. Toast shows `Rendering
  12/144`; when the last frame is written the frames summary is printed, ffmpeg is run
  synchronously (window blocked ~0.8–1.6 s for short clips; progress pill shows the last
  `Rendering` count meanwhile), then toast `Saved anim-….mp4` and the `Output` / `Last animation`
  rows update. With no keys the button shows `Add a key first`.
- **Keyboard**: `K` add key at playhead, `Shift+K` remove last key, `L` play/pause preview
  (non-modifier, ignored with Ctrl; no text fields exist). Documented in `--help` + README.
- **`--anim`/`--video`** share the same `anim_render_next`; the CLI plans the queue after the
  3-frame warm-up, prints `anim: N frames (F fps, S s, WxH, fmt) -> DIR` + per-frame
  `anim: frame i/N -> path (M ms)` + `anim frames saved: DIR (N frames, X ms)` + `video: wrote
  OUT (N frames @ F fps, X ms)`. Frame `i` (0-based) samples `t = i / fps` clamped to duration;
  animation clock = still clock + `t` (clouds/water/particles drift over the clip; with `--clock`
  deterministic). Exit codes: 2 bad/missing args, 5 frame or encode failure (frames kept), 0 ok.
- **ffmpeg**: located via `VOXEL_FFMPEG` (existing file) else `std.sys.which("ffmpeg",
  .BinaryOnly)` on PATH; run with `std.sys.Process` (`std.sys.SystemProcess` layer provided in
  `main`, argv array — no shell quoting) using `-y -hide_banner -loglevel error -framerate FPS -i
  <dir>/frame-%04d.<ext> -c:v libx264 -pix_fmt yuv420p -crf 18 -movflags +faststart <out>`.
  ffmpeg stays an external dependency (not bundled; Media Foundation encode not implemented).

### Verification (CardyCraft — "Christmas Island" 1.20.1, radius 4, RTX 3060 Laptop)

- **Tests:** `blood test` **202 passed, 0 failed** (was 198; +4 timeline tests: sampling
  1/2/3-key values + Catmull-Rom midpoint math + continuity + easing variants + clamping + fov;
  `capture_key` Orbit/Fly/Iso + editing/upsert/replace/sort/cap/play/loop-wrap/pause/preview/
  scrub/duration clamp; path-keys parser valid/invalid + rescale + frame count/time/naming/
  ffmpeg args/fps cycle; Studio rows + controls/slider/cycle/toggle/button wiring). `blood check
  gpu app` ok, `blood lint gpu app` 0 findings.
- **Smoke:** `--frames 60 --headless` world exit 0 (60 frames, 0.46 s); `--demo mesh` /
  `--demo gradient` exit 0; `VX_D3D12_DEBUG=1` 4-frame CLI animation exit 0 with zero D3D12 error
  lines; bad `--path-keys` (`1|0,0|0,0,0`) → `error: path keys: key 1: bad eye '0,0' (want x,y,z)`
  exit 2; `--anim` without `--path-keys` exit 2; `--path-ease wobbly` exit 2; `--video` to an
  unwritable path → `error: video: ffmpeg failed (non-zero exit); frames kept in …` + exit 5 with
  the 2 frames kept; `--video` alone → frames in `<out>/anim-cli-<stamp>/` + mp4, exit 0.
- **Raster animation (CLI):** 3-key orbit arc around the compound (`0s | 522.98,93.01,920.56 |
  499.28,68.38,899.78 | 45`, `1.5s | 493.87,86.38,930.48 | … | 42`, `3s | 464.94,84.65,912.28 |
  … | 48`; pivot = player spawn), `--anim target\m18-anim\frames --video captures\m18-anim.mp4
  --fps 12 --size 640x360 --renderer raster --headless`: 36 frames in 1050 ms (24–27 ms/frame),
  ffmpeg encode 1338 ms → `captures\m18-anim.mp4` 926,020 bytes (ffprobe: h264, 640×360,
  yuv420p, 12/1 fps, 36 frames, 3.000 s); total wall 3.49 s; exit 0.
- **PT + JPG animation (CLI):** `--renderer pathtrace --pt-samples 8 --format jpg --fps 12
  --seconds 0.34 --size 320x180` → 4 frames `frame-0001.jpg … frame-0004.jpg` in 467 ms
  (102–133 ms/frame), ffmpeg 138 ms → `target\m18-pt\anim-pt.mp4` (h264, 320×180, 4 frames,
  0.333 s), exit 0 (verify frame extension `--format jpg` and PT path).
- **Scripted Studio test** (`target\m18-ui-test.ps1`, `PostMessage`, `--no-settings --studio
  --radius 4`, window at (80,60), 1280×760 outer / 1264×721 client): Camera tab → `K` key 1 at
  0 s → scrub playhead 3 s → Preview off → Azimuth/Elevation slider clicks → `K` key 2 → scrub
  6 s → Preview off → sliders → `K` key 3 → `Play / Pause` (live HUD `Path 7.5s / 12.0s`, Play
  button active, Preview on, timeline playhead moving) → capture `m18-ui-preview.png` → pause
  (interactive camera returns, `Path` chip idle) → capture `m18-ui-camera-path.png` → `F9` →
  `still saved: …voxel-christmas-island-golden-hour-…png (1280x720, samples 1, 50 ms)` →
  Duration slider (→ 3 s), FPS prev (24 → 12), `Render animation` → 36 frames in 1990 ms
  (49–53 ms/frame at 1280×720), ffmpeg 756 ms → `anim-….mp4` (2.9 MB; ffprobe h264 1280×720
  yuv420p 12/1 fps 36 frames 3.000 s), toast `Saved anim-….mp4`, `Last animation: anim-….mp4
  (36f @ 12 fps)` → `WM_CLOSE` **exit 0**; no leftover `voxel`/`ffmpeg` processes.
- **Memory:** 20 s idle in Studio Camera tab open (no keys): private bytes 412.3 → 412.2 MB
  every 2 s (spread 0.1 MB). 20 s with 1 key playing in a loop (L): 410.1 MB flat every 2 s.
  48-frame CLI animation (4 s @ 12 fps, 640×360): exit 0, 48 frames in 1404 ms (~29 ms/frame);
  private bytes 410.1 MB at frame 12, 410.1 at frame 24, 383.1 at frame 48 (peak 643.8 MB is the
  region-load transient, settles lower; last 347 MB) — bounded, no per-frame growth.
- **Captures (`captures\`):** `m18-anim-sheet.png` — 2×2 contact sheet of frames 1 / 12 / 24 / 36
  of the 640×360 arc (camera visibly orbits the snowy compound: front-quarter → side → backlit
  low angle). `m18-anim.mp4` — the encoded 3 s clip. `m18-ui-camera-path.png` — live Studio
  Camera tab with the `Camera path & animation` section (`Keys 3 keys`, `Duration 12 s`,
  `Playhead 8.2 s`, `Preview path Off`, `FPS 24`, `Render animation`, `Output`, `Last animation`),
  the idle `Path 8.2s / 12.0s` chip and timeline pill with 3 key ticks in the viewport.
  `m18-ui-preview.png` — mid-playback: `Path 7.5s / 12.0s` chip with accent border + dot,
  `Play / Pause` active, `Preview path On`, timeline accent fill. `m18-ui-anim.png` — after the
  in-app render: FPS 12, `Output` frames folder, `Last animation: anim-….mp4 (36f @ 12 fps)`,
  status-bar toast `Saved anim-….mp4`. `m18-anim-pt.mp4` — the 4-frame 320×180 8 spp JPG
  path-traced test clip from `--seconds 0.34 --format jpg --renderer pathtrace --pt-samples 8`.
  (`captures\m18-out\` keeps the in-app still + the in-app mp4; its 36 PNG frames were removed
  after verification, re-run `target\m18-ui-test.ps1` to regenerate them.)

### Known gaps

- No per-key easing or tangent handles (one path-wide Linear/Smooth easing; uniform Catmull-Rom,
  no centripetal/time-aware variant), no camera roll, no fov curve beyond per-key fov lerp, no
  keyframe drag/selection/delete-one editor in the timeline strip (buttons + playhead scrub only;
  remove is LIFO, replace by re-adding at the same time), no timeline strip clicking to scrub.
- Time-lapse of time-of-day is not per-key: the clip shares the current look/time-of-day; only
  the animation clock (clouds/water/particles) advances with frame time.
- Path is in-memory only (no `path.json` / settings persistence, no `--path-file` JSON import
  yet); `--path-duration` / `--seconds` rescales key times rather than holding the tail.
- In-app MP4 encode is a synchronous ffmpeg spawn+wait (the window freezes ~0.8–1.6 s at the end
  of a clip; no progress bar during encode); ffmpeg is an external dependency (no bundled
  binary, no Media Foundation fallback); no audio, no GIF/WebM/EXR output, no 16-bit/layered
  sequences; animation frames are not kept for the clipboard; JPG sequences are 4:4:4 at
  `--quality` and then encoded yuv420p by ffmpeg.
- Light selection / shadow frustum / region streaming stay anchored to the orbit pivot, so a
  path that travels far from the pivot may lose lights or streamed terrain at the extremes;
  PT frames keep PT's existing gaps (no mist/DOF parity, grain at low spp).

## Stylised effect cards (M19)

One stylised post-effect card on top of any look (raster + DXR path-traced stills + live):
Cel / Toon, Pixelate, Posterize, Halftone, Dither, CRT, RGB Split and Sketch / crosshatch. The
card is a display-space pass on the graded LDR intermediate (`gpu/README.md` § "Stylised effect
cards (`style_ps`, M19)"), so it works regardless of preset, camera filter or FX layer and
leaves the UI overlay unaffected.

### Model (`app/style.blood`, pure, tested)

- Card ids 0..8: `off|none`, `cel|toon`, `pixelate`, `posterize`, `halftone`, `dither`, `crt`,
  `rgb_split`, `sketch`; titles `None`, `Cel / Toon`, `Pixelate`, `Posterize`, `Halftone`,
  `Dither`, `CRT`, `RGB Split`, `Sketch` (`style_kind_count`, `next_style_kind`,
  `prev_style_kind`, `style_kind_id`/`_title`/`_short`, `resolve_style_kind`).
- Per card: strength `style_amount` 0..1 (first switched on: 0.8), normalised `style_param`
  0..1 with a per-card default (`style_default_param`: pixelate 0.20 ≈ 13 px, halftone 0.35 ≈
  11 px, rgb_split 0.30 ≈ 6 px, others 0.5), `style_param2` 0..1 (reserved for custom cards)
  and an ink/outline colour `style_rgb` (display sRGB 0..1, default black).
- Param mapping helpers mirror the shader (`style_cel_bands` 3..6, `style_cel_edge_thr`
  0.20..0.07, `style_pixelate_px` 4..48 px, `style_posterize_levels` 2..16,
  `style_halftone_cell` 4..24 px, `style_dither_levels` 2..8, `style_crt_curvature` 0..0.22,
  `style_rgb_split_px` 2..16 px, `style_sketch_cell` 6..14 px; all at 720p scale, multiplied
  by `max(1, round(h/720))` in the shader). `style_param_hint(kind)` is the static hint
  ("Bands (3-6) and edge threshold", "Block size (4-48 px)", …), `style_param_detail(kind,
  param)` the current value ("4 bands, edge 0.14", "13 px", …), `style_summary(kind, amount,
  outline)` the one-line summary ("Cel / Toon · 0.90 · Ink navy" / "None").
- Outline colour cycle (`style_has_outline` = Cel / Sketch only): 0 Black `(0,0,0)`, 1 Ink navy
  `(0.06,0.09,0.20)`, 2 Neon amber `(1.0,0.62,0.10)`, 3 White `(0.97,0.97,0.95)`; ink also
  colours Halftone dots and Sketch strokes.
- CLI parsers: `parse_style_arg` → `StyleArg` (clamps amount/param to 0..1, omitted values use
  the defaults, rejects unknown kinds/garbage/too many parts), `parse_style_color_arg`
  (3 non-negative floats; 0..1 directly, otherwise 0..255 bytes / 255).
- **State flow:** `QuickState` holds `style_kind` (u64), `style_amount`, `style_param`,
  `style_param2`, `style_outline` (u64), `style_rgb` (`[f32; 3]`) with helpers
  `style_set_kind`, `cycle_style_card`, `cycle_style_outline`, `style_reset`. `LightRig` carries
  `style_kind` (u32), `style_amount`, `style_param`, `style_param2`, `style_rgb`; `time_rig` /
  `rig_neutral` start with None, `time_in_rig` / `apply_filter` / `apply_fx` / `apply_tweaks`
  copy them **untouched**, and `QuickState.current_rig` stamps them from QuickState *after*
  time, tweaks, filter and FX layer, so a camera filter never scales the card. `rig_to_params`
  copies them to `gpu.SceneParams.style_kind` (as f32) / `style_amount` / `style_param` /
  `style_param2` / `style_rgb`. The live loop, stills, accumulation, PT stills and animation
  frames all go through `current_rig` → `rig_to_params`.
- **Independence:** `set_look` keeps the active card (like a modifier), `apply_recipe` resets it
  to None (no recipe bundles one), `reset_all_settings` resets it to None, and the in-app batch
  snapshot (`BatchState`) captures/restores all style fields so "Render batch" leaves the
  user's card untouched. `--style` overrides recipe/settings precedence: CLI > recipe (None) >
  `settings.json` > None.

### Studio UI (Finishing tab → `Effect card`)

- New top section `SEC_FIN_STYLE` "Effect card" (`studio_build_rows` tab 3): row `Card` cycle
  (`CID_C_STYLE_CARD`: None → Cel / Toon → Pixelate → Posterize → Halftone → Dither → CRT →
  RGB Split → Sketch → None; switching on lifts a zero strength to 0.8 and sets the card's
  default param), `Strength` slider (`CID_T_STYLE_AMOUNT`, 0..1), `Param` slider
  (`CID_T_STYLE_PARAM`, 0..1), a two-line `Param hint` row (`I_STYLE_HINT`: static hint + ·
  + live value), `Outline` colour cycle (`CID_C_STYLE_OUTLINE`) shown only for Cel / Sketch,
  and an `Active` summary row (`I_STYLE_SUMMARY`). Strength/Param/hint/Outline rows appear
  only while a card is selected; `Active` always shows ("None"). Slider values are 2-decimal
  slot-cached (`studio_slider_text`); double-click resets Strength to 0.8 and Param to the
  current card's default. All controls bump `settings_rev` on change.
- Finishing → `Active effects` (`RK_RIGINFO`) gains an `Effect card` row (`R_STYLE`) showing
  `studio_rig_text` = the same summary from the effective rig (`style_summary(rig.style_kind,
  rig.style_amount, q.style_outline)`).

### Settings (`app/settings.blood`)

- `AppSettings` adds `style_kind` (default 0), `style_amount` (0.8), `style_param` (0.5),
  `style_outline` (0); `normalize_settings` wraps `style_kind % 9` and `style_outline % 4`,
  clamps amount/param to 0..1; old files without the keys keep the defaults (None).
  `to_settings` writes the QuickState fields; `--no-settings` skips load/save as usual.
  `style_rgb` resolves from `style_outline` on load (a `--style-color` override is session-only).

### CLI

`--style KIND[,AMOUNT[,PARAM]]` (`cel`, `toon`, `pixelate`, `posterize`, `halftone`, `dither`,
`crt`, `rgb_split`, `sketch`, `off`/`none`; amount/param clamp; bad input exits 2) and
`--style-color R,G,B` (0..1 floats or 0..255 bytes; display sRGB). `--style` works in demo mesh
+raster/PT stills/animation frames; `--style off` reproduces the no-style still byte-for-byte.
The still `still saved:` log line is unchanged (no extra style line).

### Verification (CardyCraft "Christmas Island" 1.20.1, RTX 3060 Laptop, radius 5 unless noted)

- **Tests/lint/build:** 205 workspace tests (+3: `style cards: ids, labels, param mapping
  helpers, outline colours and summaries`; `style args: --style KIND[,AMOUNT[,PARAM]] and
  --style-color parsing, clamping and bad input`; `style state: studio controls, rows, filter
  pass-through, recipes, settings round-trip`) all green; `blood check gpu app` ok; `blood lint
  gpu app` 0 findings; `blood build app.main -o target\voxel.exe` ok.
- **Smoke/debug:** `--frames 60 --style cel` (demo mesh) exit 0; world radius 4 `--frames 60
  --style cel,0.9` exit 0 (60 frames in 0.46 s, 129 fps); `--demo gradient --frames 20` and
  `--demo mesh --frames 20 --style halftone` exit 0; `VX_D3D12_DEBUG=1 --frames 20 --style
  cel` and `--style crt,1.0,0.5` exit 0 with no D3D12 debug-layer messages (2,205-byte log).
  Bad args (`--style bogus`, `--style cel,abc`, `--style cel,0.5,0.2,9`, `--style-color 1,2`,
  `--style-color 300,0,0`) exit 2 with an error line.
- **No-style unchanged:** pre-M19 `target\voxel-pre-m19.exe` vs new exe with identical args
  (`--preset golden_hour --radius 5 --size 1280x720 --clock 2.0 --format png --render`) produce
  byte-identical PNGs (MD5 `7176C33D344A84CD19BCD18DDAB9DD29`); `--style off` reproduces the
  same file. The style draw is skipped entirely when kind 0 or amount 0 (`scene_style`).
- **Stills (1280×720, radius 5, `--no-settings --clock 2.0`, clean template, PNG):**
  - `--preset golden_hour --style cel,0.9` → 65 ms (4 bands, ink outlines + flat snow/water);
  - `--preset clean_daylight --style pixelate,1.0,0.18` → 45 ms (12 px mosaic blocks);
  - `--preset golden_hour --style crt,1.0,0.5` → 66 ms (k 0.11 curvature, black border,
    3 px scanlines, phosphor mask/vignette);
  - `--preset clean_daylight --style halftone,1.0,0.3` → 63 ms (10 px cell, mono dots);
  - `--preset clean_daylight --style rgb_split,1.0,0.55` → 67 ms (≈10 px radial shift);
  - `--preset golden_hour --style dither,1.0,0.35` → 64 ms (4 levels/channel Bayer 4×4);
  - `--preset golden_hour --style posterize,0.95,0.2` → 53 ms (5 levels/channel);
  - `--preset clean_daylight --style sketch,0.95,0.5` → 65 ms (10 px hatch + crosshatch).
- **Other paths:** FXAA off + `--style cel,0.9` → exit 0, distinct hash from FXAA-on (direct
  style → still target, 64 ms); DXR pathtrace 16 spp + `--style pixelate,1.0,0.18` → exit 0,
  `still saved: ... (1280x720, pathtrace 16 spp, 464 ms)` (same post tail); transparent PNG +
  `--style cel,0.9` → exit 0, alpha sampled: 324 zero / 57,222 opaque / 54 partial pixels
  (coverage carried through); `--format jpg --quality 90 --style halftone,1.0,0.3` → exit 0
  (504,137-byte JPG); `--style cel,0.9 --style-color 255,170,30` → amber ink outlines;
  `--anim target\m19-anim --fps 2 --path-keys ... --style pixelate,1.0,0.18` → 4 frames
  640×360 in 115 ms (23–26 ms/frame), exit 0.
- **Settings e2e (temp LOCALAPPDATA):** `--frames 5 --style dither,0.65,0.4` writes
  `"style_kind":5,"style_amount":0.65000004,"style_param":0.4,"style_outline":0`; a reload run
  without `--style` renders a still byte-identical (MD5 `C847D2E5…`) to an explicit
  `--style dither,0.65,0.4` run at 640×360.
- **Scripted Studio test** (`target\m19-ui-test.ps1`, `PostMessage`, `--no-settings --studio
  --preset golden_hour --radius 4`, window at (80,60), 1280×760 outer / 1264×721 client):
  Finishing tab → capture `m19-ui-style-none.png` → Card cycle next → `Cel / Toon`
  (Strength 0.80, Param 0.50, hint "Bands (3-6) and edge threshold · 4 bands, edge 0.14",
  Outline Black, Active "Cel / Toon · 0.80 · Black") → capture `m19-ui-style.png` → Outline
  next → `Ink navy`, Strength slider → 0.92, Param slider → 0.40 (hint "… · 4 bands, edge
  0.15", Active "Cel / Toon · 0.92 · Ink navy") → capture `m19-ui-style-ink.png` → F9 still
  `still saved: …\m19-out\voxel-christmas-island-golden-hour-20261223-204410.png (1280x720,
  samples 1, 57 ms)` → `WM_CLOSE` **exit 0**, no leftover `voxel` processes.
- **Memory (20 s idle, 2 s samples, private bytes):** world mode `--style cel,0.9` (radius 4):
  415.2 → 415.1 MB flat (spread 0.1 MB, exit 0); Studio Finishing tab open with Cel active:
  415.5 → 415.4 MB flat (spread 0.1 MB, exit 0). `target\m19-mem-test.ps1` reproduces both.

### Captures (`captures\`)

- `m19-style-sheet.png` — 2×3 contact sheet (1280×1080) of the six required cards: Cel / Toon,
  Pixelate, Halftone, CRT, RGB Split, Sketch / Crosshatch.
- `m19-style-cel.png` — golden_hour `--style cel,0.9`: flat 4-band shading in snow/water,
  dark ink outlines on terrain, buildings and trees.
- `m19-style-pixelate.png` — clean_daylight `--style pixelate,1.0,0.18`: 12 px square mosaic
  blocks over the whole frame.
- `m19-style-halftone.png` — clean_daylight `--style halftone,1.0,0.3`: black-and-white 45°
  halftone dots, paper white sky/snow with dense ink dots in trees/water.
- `m19-style-crt.png` — golden_hour `--style crt,1.0,0.5`: curved CRT tube with black bezel
  border, scanlines and subtle phosphor mask.
- `m19-style-rgb-split.png` — clean_daylight `--style rgb_split,1.0,0.55`: red/blue radial
  fringes on every edge, strongest toward the corners.
- `m19-style-sketch.png` — clean_daylight `--style sketch,0.95,0.5`: pencil outlines, paper
  tone, diagonal hatching and dark crosshatch in shadows/trees.
- `m19-style-dither.png` (golden_hour `dither,1.0,0.35`: Bayer 4×4 banding in sky/water),
  `m19-style-posterize.png` (golden_hour `posterize,0.95,0.2`: flat 5-level colour bands).
- `m19-ui-style.png` — live Studio Finishing tab: `Effect card` section at the top (Card
  `Cel / Toon`, Strength 0.80, Param 0.50, Param hint, Outline `Black`, Active `Cel / Toon ·
  0.80 · Black`), world rendered live with cel shading/ink outlines, `Active effects` →
  `Effect card: Cel / Toon · 0.80 · Black`.
- `m19-ui-style-none.png` (before selecting a card: only Card `None` + Active `None`),
  `m19-ui-style-ink.png` (bonus: after outline cycle → `Ink navy`, Strength 0.92, Param 0.40),
  `m19-out\voxel-christmas-island-golden-hour-20261223-204410.png` — the F9 still saved with
  the live styled card (`Cel / Toon · 0.80 · Black`, 1280×720).

### Known gaps

- **Custom `.vxshader` HLSL cards (P3) are NOT implemented** — no `%LOCALAPPDATA%\Voxel\shaders`
  drop-in folder, no header `@name`/`@param` parsing, no runtime `dxc` compile via `CreateProcess`,
  no custom PSO cache/error surfacing, no Studio "Custom card" cycle or `--style hlsl:<name>`,
  no sample shader folder. Reserved contract hooks (documented in `gpu/README.md`):
  `SceneParams.style_param2` @532 → `VxSceneGpu.style.w`, `g_style_rgb.w` custom flag, styled
  LDR target RTV 11 / SRV 76, and the existing post root signature (`b0` 12 dwords, `b1` scene
  CBV, `t0` SRV, `s0` static sampler) for a user `ps_6_0` PSO.
- Single active card only: not a reorderable/stacked effect chain, no per-card masks/blend
  modes, no card keyframes in the camera-path timeline, no per-card intensity curve.
- From the PLAN card list, there is no watercolour/paper card (Sketch covers pencil +
  crosshatch; Posterize/Dither cover quantisation); no per-card outline-thickness slider
  (fixed 1 px @720p 3×3 Sobel), Cel's param folds band count + edge threshold together, CRT
  is a hard black tube border (no bezel softness/phosphor bloom), RGB split is radial only,
  Halftone/Sketch have no paper-colour control.
- Card is Studio Finishing + CLI only (no Quick dock chip, no visual thumbnails/presets).
- `style_rgb` custom `--style-color` is not persisted (only the outline preset index is);
  a recipe always resets the card to None (no recipe bundles one).
- The pass works in encoded sRGB after ACES/bloom, so it does not feed bloom or interact with
  exposure; accumulation stills apply the card per jittered sub-frame before linear averaging
  (sub-pixel jitter slightly perturbs Sobel/dither/halftone patterns).

## Expanded look presets (M20)

22 built-in look rigs (12 Featured modern defaults + 10 Classics, 2016-2018) in the PLAN §6.4
order, plus a world-mood look suggestion computed from the loaded region.

### The 22 presets (`LOOK_IDS`, picker/cycle order)

| # | id | Name | Category | Time | Look |
|---|---|---|---|---|---|
| 0 | `golden_hour` | Golden Hour | Featured | 17:20 (17.333) | Default: warm low sun, physical sky, AgX-style grade, restrained bloom, PBR water (unchanged). |
| 1 | `clean_daylight` | Clean Daylight | Featured | 12:00 | Soft clear noon, neutral grade, gentle dust, no gimmicks (unchanged). |
| 2 | `blue_hour` | Blue Hour | Featured | 18:42 (18.7) | Just after sunset: deep cool blue sky, first warm windows, slight moon/stars (unchanged rig). |
| 3 | `starry_night` | Starry Night | Featured | 23:00 | Clear moonlit night, dense stars, mirror-calm water, glowing windows (unchanged). |
| 4 | `snowfall` | Snowfall | Featured | 10:30 (10.5) | Heavy falling snow (snow particles 0.95, size 1.3, bokeh 0.85), overcast soft cool sun, cool shadows, cloud deck 0.90, mist 0.40, gentle bloom 0.14, natural filter. |
| 5 | `snow_spires` | Snow Spires | Featured | 16:45 (16.75) | Cold overcast daylight, dense cloud slab, falling snow bokeh, low mist, warm emissives (unchanged). |
| 6 | `ocean_aerial` | Ocean Aerial | Featured | 13:30 (13.5) | Bright high-sun day, open-ocean water_wave 1.40 + reflection 1.30 + high caustics/foam, clouds 0.55, high blue horizon sky, low dust, natural-vivid grade. Look only: no wave geometry or ocean generator (Turquoise water in CardyCraft is minimal). |
| 7 | `mirror_palace` | Mirror Palace | Featured | 17:48 (17.8) | High-key pink/teal Gradient backdrop (pink top, teal lower), low warm sun, mirror-calm water (wave 0.12, reflection 1.50), warm emissive_gain 1.30, bloom 0.28, soft flare, `golden_warm` default filter, lifted gamma. |
| 8 | `diorama_white` | Diorama White | Featured | 11:30 (11.5) | Studio-white product shot, mist cloud sea, tilt-shift 0.35, all FX off (unchanged). |
| 9 | `golden_aerial` | Golden Aerial | Featured | 17:30 (17.5) | Warm 3200 K low sun, golden haze (fog start/end 0.55/1.35), tilt-shift 0.45 miniature blur, saturation 1.05, dust 0.30, bloom 0.22, flare 0.45, `golden_warm` default filter. Top-down framing is up to the user/recipe. |
| 10 | `pastel_dream` | Pastel Dream | Featured | 15:00 | High-key pastel gradient, lifted low-contrast grade, macro DOF + tilt, petals/sparkles (unchanged). |
| 11 | `moonlit_hub` | Moonlit Hub | Featured | 23:30 (23.5) | Clear night Sky (stars 0.95, moon 1.60), deep indigo/teal horizon, emissive_gain 1.50, bloom 0.34, star filter 0.50, dust 0.25, flare 0.15, mirror-ish water (wave 0.25 / refl 1.30). |
| 12 | `vanilla_morning` | Vanilla Morning | Classics | 08:00 | Fresh morning, low warm sun (~14°), pastel-blue sky, light haze (fog 0.75-1.90), natural colours, no FX, no particles, no mist. |
| 13 | `clear_noon` | Clear Noon | Classics | 12:00 | High crisp sun (~62°), deep blue sky, strong white sun, saturation 1.14 / contrast 1.10, no FX, no particles, micro-PBR 0.70. |
| 14 | `sunset_drama` | Sunset Drama | Classics | 18:09 (18.15) | Low orange-red 2600 K sun, violet-to-orange Gradient sky, high contrast 1.12, god rays 1.0, flare 0.75, leak 0.15 (phase 0.70), `golden_warm` default filter. |
| 15 | `artemis_night` | Artemis Night | Classics | 22:30 (22.5) | Indigo starry Sky (stars 0.85), cool ambient vs warm windows (emissive_gain 1.60), bloom 0.36, halation 0.35, warm tint [1.08, 0.98, 0.90], dust 0.30, star filter 0.35. |
| 16 | `aurora_night` | Aurora Night | Classics | 00:30 (0.5) | Deep navy Sky with a glowing teal-green horizon band (sky_horizon [0.06, 0.34, 0.28]), stars 0.90, moon 0.55, bloom 0.40, emissive_gain 1.55, calm water (wave 0.15 / refl 1.35), drifting sparkles; no animated aurora ribbon. |
| 17 | `dark_peaks` | Dark Peaks | Classics | 15:00 | Moody cool daylight: low-ish sun (24°), dark overcast cloud deck 0.90, stronger cold fog (0.45-1.35), cool tint [0.94, 0.98, 1.06], contrast 1.14, saturation 0.92, vignette 0.22, dust 0.25, Gradient grey-blue backdrop. |
| 18 | `winter_overcast` | Winter Overcast | Classics | 12:30 (12.5) | Bright cool whiteout: soft white sun, cloud deck 0.92, mist 0.36, cool tint [0.96, 0.99, 1.05], exposure 0.66, bloom 0.10, very light snow (kind 1, amount 0.15), pale grey Gradient backdrop. |
| 19 | `neon_night` | Neon Night | Classics | 00:40 (0.667) | Dark starry Sky (stars 0.75), purple/teal horizon, emissive_gain 1.90, bloom 0.45, star filter 0.55, magenta/cyan leak 0.25 (phase 0.62), halation 0.40, saturation 1.12, contrast 1.10, dust 0.20. |
| 20 | `neon_city` | Neon City | Classics | 19:00 | Dusk afterglow Sky (deep blue-violet zenith, violet-orange horizon, stars 0.30, moon 0.45), emissive_gain 1.80, bloom 0.50, flare 0.40, leak 0.30 (phase 0.48), saturation 1.15, contrast 1.08, dust 0.35, star filter 0.30. |
| 21 | `noir` | Noir | Classics | 21:00 | Mono high contrast, low rim sun, bloom + halation, vignette, grain, subtle DOF (unchanged). |

The 8 original rigs (0-3, 5, 8, 10, 21) keep their tuned values byte-for-byte: rendering
`golden_hour`, `diorama_white`, `pastel_dream` and `noir` with `--clock 2.0` is SHA-256 identical
to the pre-M20 executable. Each new rig fills the full `LightRig` (sun/sky/ground/fog colours,
exposure/ambient/shadow, bloom, grade, tint/halation/lift/gamma/mono, cloud slab, particles,
mist, backdrop kind/colours, water wave/reflection/caustics/foam, micro-PBR, emissive gain, leaf
translucency, god rays, DOF/tilt-shift, lens flare/leak/phase/star filter, default filter id).
`time_rig`/`time_in_rig` still keep the new backdrop/mist/water/clouds/particles/FX/tweaks and
drive sun/sky/moon/stars/exposure; `apply_filter` and `apply_fx` preserve them. `look_category`
returns "Featured" (indices 0-11) or "Classics" (12-21). `--preset` accepts all 22 ids or
display labels (case/space/hyphen tolerant); unknown values exit 2. Default remains
`golden_hour`. Warm showcase presets (`mirror_palace`, `golden_aerial`, `sunset_drama`) default
to the `golden_warm` camera filter, all other looks default to `natural` (their grade is baked
into the rig). `light_time_hours`/`look_time_hours` read `scene.builtin_presets()` (all 22
present) with fallbacks for every id.

### Studio + Quick UI

- **Quick look chip:** cycles the 22-preset `look_cycle()` order (Featured 12 then Classics 10);
  label width is measured per frame so "Winter Overcast"/"Mirror Palace" never clip.
- **Studio -> Look -> Preset:** two labelled sections replace the old 2x4 grid: `Featured`
  ("12 modern looks", 2 columns x 6 rows) and `Classics` ("10 classic looks", 2 columns x 5
  rows) with the active look highlighted (accent hairline + medium text + text1). Preset button
  ids are `CID_B_PRESET0..CID_B_PRESET0+21` = 300..321 (moved out of the old 60..67 range so it
  no longer collides with FX/theme/size ids); arg = cycle index. `StudioRows` capacity raised
  96 -> 128 (Look tab worst case with Advanced open is ~68 rows, with 22 presets + labels).
  Top of the Preset section: info row "For this world" -> suggested look name (`Snow Spires`,
  from `StudioInfo.suggested`) and an `Apply suggestion` button (`CID_B_APPLY_SUGGEST` 322)
  shown only while a suggestion is live.

### World-mood suggestion (PLAN §1.2)

During the existing water/metal scan (`scan_water_metal_rules_clip`) the region scan now also
tracks the **surface palette**: for each XZ column its top-most non-air block, counted as
surface blocks and split into snow/ice-family tops (state names containing `snow`, `ice` or
`frozen`: snow/snow_block/powder_snow/snowy_grass_block, ice/packed_ice/blue_ice/frosted_ice,
frozen_ocean/frozen_river) and water-class tops (water scan class, material rules included).
It also stores total non-air and total snow/ice block counts for reference. Whole-region
non-air blocks are dominated by underground stone: CardyCraft has 34,855 snow/ice of 3,692,774
non-air blocks (0.9%), while 82% of its surface columns are snow/ice - so the fractions are
computed over the surface palette, which actually describes the biome mix. Emissive count is
`lights_total` from the emissive scan (all emissive blocks, material rules included) and
chunks is `chunks_loaded`.

`MoodStats { non_air, snow_ice, water, emissive, chunks }` -> pure `suggest_look(stats)`:

| Condition (checked in order) | Suggested look |
|---|---|
| `non_air == 0` (empty region) | `golden_hour` |
| `snow_ice >= 8%` of surface blocks | `snow_spires` |
| `water >= 14%` of surface blocks | `ocean_aerial` |
| `emissive >= 12 per chunk` OR `emissive >= 2%` of surface blocks | `neon_night` |
| otherwise | `golden_hour` |

Load log: `suggested look: <id> (<why>)`, e.g. CardyCraft radius 5:
`suggested look: snow_spires (snow 82% water 14% emissive 8/chunk)` (why string = rounded
snow%, water% and rounded emissive blocks/chunk, `mood_why`).

UX:
- After the initial region load and after every streaming/reload `load_region`, the app calls
  `q.offer_suggestion(id, SuggestionGate { enabled, muted })`. `enabled` = `--suggest` on
  (default), `muted` = explicit `--preset` or `--recipe`. `q.look_picked` is reset after the
  startup look selection, so settings-loaded looks do not mute the first offer; selecting any
  look/preset/recipe (or clicking the chip) calls `set_look`, which clears the suggestion and
  sets `look_picked` for the session (later reloads store the id but do not re-show the chip).
- Quick mode: a quiet chip with an accent dot and accent hairline, `Suggested: Snow Spires`,
  sits top-left under the camera HUD chip (below the path HUD chip when the camera path has
  keys); `QuickLayout.suggest_chip` is zero-width when inactive. Clicking it applies the look
  (`apply_suggested_look` -> `set_look` + toast `Look: Snow Spires`), which also moves the
  Light slider to the suggested time and resets the camera filter/FX.
- Studio -> Look: "For this world: Snow Spires" info row + `Apply suggestion` button.
- `--suggest off` (or `--preset` / `--recipe`) hides the chip and Studio button; the load log
  line still prints. `--suggest bad` exits 2.
- Material-rule or clip remeshes recompute the scan stats but do not re-offer a suggestion until
  the next region load/reload.

### Verification (M20)

- **Tests:** 208 app tests green (+3 new: world-mood thresholds/reasons, QuickState offer/apply/
  gate + Studio rows/22-button grid, new rigs preserved through time_in_rig/filter/FX/params;
  existing cycle/range tests updated for 22 looks), `blood check gpu app` ok, `blood lint gpu app`
  0 findings, build ok.
- **CLI:** all 22 `--preset` ids (plus label `"Mirror Palace"`) exit 0 at radius 0; bad
  `--preset` / `--suggest maybe` exit 2; `--suggest off` exit 0. World `--frames 60` radius 4 exit 0
  (90.9 fps); `--demo mesh` / `--demo gradient` exit 0; `VX_D3D12_DEBUG=1 --frames 20 --preset
  neon_night` exit 0 with 0 error/validation lines; existing-look renders byte-identical to
  `voxel-pre-m19.exe` (golden_hour, diorama_white, pastel_dream, noir, `--clock 2.0` 1280x720).
- **Scripted UI** (`target\m20-ui-test.ps1`, `PostMessage`, CardyCraft, `--no-settings --radius 5`,
  window at (80,60), 1280x760 outer / 1264x721 client): Quick mode shows `Suggested: Snow Spires`
  -> click chip at (80,110) -> look chip `Snow Spires ▾`, Light 16:45, chip gone, snow particles,
  toast `Look: Snow Spires`; F9 still saved
  `target\m20-out\voxel-christmas-island-snow-spires-20261223-210521.png` (3840x2160); Studio
  Look tab screenshot with 12 Featured + 10 Classics buttons + For this world + Apply suggestion;
  `--preset neon_night` run shows no suggestion chip; all three runs `WM_CLOSE` exit 0, no
  leftover `voxel` processes.
- **Memory (20 s idle, 2 s samples, private bytes, CardyCraft radius 4):**
  `target\m20-mem-test.ps1` - Quick mode with live suggestion chip 416.1 -> 416.1 MB (spread
  0.0 MB); Studio Look tab with suggestion + 22-preset grid 416.5 -> 416.4 MB (spread 0.1 MB);
  both exit 0, no leftover processes.

### Captures (`captures\`)

Stills: 1280x720 `--render --size 1280x720 --radius 5 --no-settings --headless --clock 2.0
--elev 18` on CardyCraft (default azimuth 41.25) for all 14 new looks plus `golden_hour` and
`snow_spires` references (`captures\m20-preset-<id>.png` with underscore ids). Hero stills also
exist under the hyphenated names requested by the slice: `m20-preset-neon-night.png`,
`m20-preset-mirror-palace.png`, `m20-preset-sunset-drama.png`, `m20-preset-artemis-night.png`,
`m20-preset-golden-aerial.png`, `m20-preset-winter-overcast.png` (identical copies of the
underscore files; `m20-preset-snowfall.png` already matches). Best picks for design/screens
later: neon-night, mirror-palace, sunset-drama, artemis-night, golden-aerial, snowfall.

- `m20-presets-sheet.png` - 4x4 contact sheet (1600x1004, labelled): Snowfall, Ocean Aerial,
  Mirror Palace, Golden Aerial / Moonlit Hub, Vanilla Morning, Clear Noon, Sunset Drama /
  Artemis Night, Aurora Night, Dark Peaks, Winter Overcast / Neon Night, Neon City, Golden Hour
  (ref), Snow Spires (ref).
- `m20-preset-snowfall.png` - heavy snow bokeh flakes, overcast whiteout, mist band, cool blue
  shadows (distinct from Winter Overcast by the dense falling snow).
- `m20-preset-ocean_aerial.png` - crisp bright day, deep blue sky, stronger shadows, low dust
  (look-only: no open ocean in CardyCraft).
- `m20-preset-mirror_palace.png` - high-key rose/peach palace look with warm sun, `golden_warm`
  filter, soft mist; the pink-top/teal-bottom Gradient backdrop lives in the rig (not visible at
  this low looking-down orbit framing where fog/snow fill the top band).
- `m20-preset-golden_aerial.png` - warm golden haze, low golden sun, miniature tilt-shift.
- `m20-preset-moonlit_hub.png` - deep blue night, lit compound, stars, soft star glints.
- `m20-preset-vanilla_morning.png` - fresh morning, low warm sun, blue shadows, crisp light.
- `m20-preset-clear_noon.png` - bright high-sun noon, crisp deep-blue shadows, no FX.
- `m20-preset-sunset_drama.png` - orange/pink sunset sky, god rays, lens flare + light leak.
- `m20-preset-artemis_night.png` - indigo/violet starry night, glowing warm windows, halation.
- `m20-preset-aurora_night.png` - navy-to-teal aurora-night glow, stars, calm water, sparkles
  (no animated aurora ribbon).
- `m20-preset-dark_peaks.png` - cool overcast moody daylight, dark trees, cold fog, vignette.
- `m20-preset-winter_overcast.png` - bright cool whiteout, soft light, very light snow, mist.
- `m20-preset-neon_night.png` - dark starry neon night: cyan star-filter sparkles, deep
  blue/purple glow, magenta leak on the right edge.
- `m20-preset-neon_city.png` - violet/pink dusk with orange horizon glow, boosted signs, bloom.
- `m20-preset-golden_hour.png`, `m20-preset-snow_spires.png` - same-framing reference stills.
- `m20-ui-suggest.png` - live Quick mode over CardyCraft: `Suggested: Snow Spires` chip with
  accent dot under the camera HUD chip (Golden Hour still active).
- `m20-ui-suggest-applied.png` - after clicking the chip: look chip `Snow Spires ▾`, Light 16:45,
  suggestion chip gone, snowfall live, toast `Look: Snow Spires`.
- `m20-ui-presets.png` - live Studio Look tab: `For this world / Snow Spires`, `Apply
  suggestion` button, `Featured / 12 modern looks` 2x6 grid, `Classics / 10 classic looks` 2x5
  grid, `Golden Hour` highlighted active; Recipes section below.
- `m20-ui-preset-explicit.png` - `--preset neon_night` over CardyCraft: Neon Night active, no
  suggestion chip (explicit preset mutes it).

### Known gaps (M20)

- **No animated aurora ribbon**: `aurora_night` is a deep navy Sky with a teal-green horizon
  glow, stars and sparkles; there is no procedural aurora curtain/ribbon shader and no
  time-varying sky pulse.
- **Moon phases / moon size not modelled**: `LightRig` carries `moon_dir`/`moon_intensity` and
  stars only; `scene.LookPreset.moon_size` is not represented in the renderer (moon is a fixed
  pale disc + glow scaled by `moon_intensity`), so `moonlit_hub`'s 2.0x harvest moon is a
  stronger glow + sky grade, not a larger disc, and there are no moon phases.
- **`ocean_aerial` is look-only**: it tunes `water_wave` (1.4), `water_reflection` (1.3),
  caustics/foam and sky/grade; there is no wave geometry, planar mirror pass or ocean/water
  generator, so CardyCraft (mostly snow with small water areas) shows the look as a crisp bright
  day rather than open ocean. `mirror_palace`'s mirror-calm water uses the same planar-like
  reflections (no real planar mirror pass).
- **Suggestion scope**: only four outcomes (golden_hour / snow_spires / ocean_aerial /
  neon_night) from surface palette + emissive density; no biome names, no minimum-world-size
  guard beyond `non_air == 0`, no mirror/aurora/skies suggestions. Computed on initial load and
  streaming reloads, not re-offered after material/clip remesh, and muted for the session once
  any look is picked. `--suggest off` hides UI only (log still prints).
- **Backdrop gradients at low orbit elevation**: Gradient backdrop mixes by world ray elevation
  (bottom colour dominates when the orbit camera looks down), so `mirror_palace` and
  `sunset_drama` show their lower gradient colour + fog/snow in the default framing; the top
  colour only appears when the sky above the horizon is in frame (`--elev 8-12`), and Gradient
  backdrops replace the procedural sky (no clouds/sun disc/moon/stars in those rigs).
- **Snowfall / Winter Overcast particles** are the existing screen-space camera-volume flakes
  (no accumulation, wind drift, or world snow cover); `snowfall` is heavy flake density + size +
  bokeh, `winter_overcast` is light density.
- Preset thumbnails / hover previews in the Studio grid are not implemented (text buttons
  only); no user-editable preset definitions yet (the 22 are compiled-in rigs mirroring
  `scene.builtin_presets()`); recipes keep their 7 fixed look ids (existing looks only).

## DXR polish — denoiser, BLAS cache, PT mist + volumetric clouds (M21)

Second slice on the DXR 1.1 path-traced still renderer (`gpu/` + `app/`; raster stills stay
byte-identical). See `gpu/README.md` "DXR 1.1 path-traced stills" for the native/shader details.

- **Denoiser (`pt_denoise` @560, `SceneParams` 560 → 576 B; `VxSceneGpu` stays 624 B with
  `pt.w` = flag; `VxPtGpu.clouds.w` = flag).** 5-pass à-trous edge-avoiding wavelet filter in
  `gpu/shaders/pt_denoise.hlsl` (`pt_denoise_cs`, `cs_6_0`, `pt_denoise_dxil.inc`): passes at
  steps 1/2/4/8/16, 5×5 B3-spline kernel, edge-stop weights from primary-hit guides written on
  sample 0 — `guide0 = (world normal xyz, hit distance)`, `guide1 = (albedo rgb, coverage)` for
  hits, `(0,0,0,1e5)` / `(cloud opacity, coverage 0)` for misses (`sky_cloud_alpha_guide` = an
  8-step deterministic cloud-opacity march so cloud edges survive). Weights: normal
  `exp(-24(1-dot))`, relative depth `exp(-16|d1-d0|/min)`, albedo `exp(-6|a1-a0|)`, coverage
  `1-smoothstep(0.15,0.6,|cov1-cov0|)`; miss/sky pixels filter only at steps ≤ 4 px (passes 3/4
  skip them, so clouds are not smeared). Only RGB is filtered; alpha/coverage passes through
  unchanged (transparent matte edges stay clean). Ping-pong RGBA32F buffers; resolve reads the
  denoised buffer (`pathtrace_resolve.hlsl` `r0.w` flag + `t1` root SRV) instead of raw
  accumulation. `pt_denoise` = 1 on (default) / 0 off, clamped in `clamp_pt_denoise` and the C
  packer; guides + ping-pong are per-still transients released after each still.
- **CLI / settings / Studio:** `--pt-denoise on|off` (aliases 1/0, true/false, yes/no; exit 2
  with `error: --pt-denoise expects 'on' or 'off'` otherwise); settings `pt_denoise` bool
  (default true, CLI > settings > default); Studio Render tab row **PT denoise** toggle
  (`CID_G_PT_DENOISE = 209`, shown only in PathTrace mode, On default, accent active when on);
  `Reset all settings` restores on. Saved PT stills log
  `pathtrace N spp + denoise` (`+ denoise` omitted with `--pt-denoise off`); native still log adds
  `+ denoise (blas N reused, M built)`. `--pt-denoise` with raster renderer is accepted and inert.
- **BLAS cache:** per mesh slot (`pt_blas[]` keyed by slot + vertex/index counts), valid while
  the unified geometry cache revision is unchanged. Repeated stills reuse all BLAS (`blas 178
  reused, 0 built`); any mesh upload/destroy (region reload / clip remesh / material remesh)
  bumps `mesh_revision`, rebuilds the geometry cache and flushes/rebuilds the BLAS cache. New
  BLAS are committed only after the still's fence wait; cached BLAS are released on geometry
  revision change, `pt_release`, and app destroy. TLAS/scratch/instances/records/acc/guides/
  ping-pong remain per-still transients.
- **PT visual parity:** primary-hit mist band (`mist_at_hit`, identical formula to
  `world.hlsl apply_mist`, after distance fog); primary-miss cloud sea / horizon mist
  (`mist_ray_color`, 12 jittered steps over 220 blocks, extinction
  `density·exp(-h/falloff)·wisp·0.10`, applied for `dir.y < 0.03` so upward sky rays are not
  veiled — diorama recipe now shows a white cloud sea wrapping the floating island); volumetric
  cloud slab in Miss (same 14-step march as `sky.hlsl`: 3D fbm density, 3 sun-transmittance
  taps, powder/ambient/silver lining, moonlit night; per-pixel/per-sample jitter averaged by
  accumulation); backlit `FLAG_LEAF` translucency (`leaf_t = leaf_translucency·2.4`, back term +
  shadow ray `trans_shadow` 1/0.5 + ambient floor, same as `world.hlsl`).
- **Verification (CardyCraft radius 5 unless noted, RTX 3060 Laptop, `--no-settings`, 1280×720
  golden view `golden_hour --time 17.8 --azimuth 184 --elev 14`):** 209 workspace tests (+1:
  `pathtrace denoise: parsing, clamping, studio toggle, settings`), `blood check gpu app` ok,
  `blood lint gpu app` 0, build ok, `--frames 60` Quick + Studio exit 0, `VX_NO_DXR=1` falls back
  to raster exit 0 with note, bad `--pt-denoise` exit 2. `VX_D3D12_DEBUG=1` PT 16 spp denoise +
  BLAS cache: 0 errors, 3 pre-existing `ClearRenderTargetView` clear-value warnings; 4-frame PT
  anim with BLAS reuse: 0 errors, 6 clear-value warnings (same pre-existing type). Raster still
  with `--clock 2.0` is byte-identical (SHA-256 `60AE14B5…`) to the pre-M19 executable. In-app
  F9 PT still with denoise on saved a PNG (842 KB), app alive, WM_CLOSE exit 0; `--anim`
  4 frames 320×180 8 spp worked; transparent PT `--transparent` 8 spp denoise preserves 0.33 %
  partial-coverage edge pixels (3.3 % alpha-0 sky).
- **Timings (in-app F9, GPU still ms / saved ms):** 16 spp denoise on 1st 459.8 / repeat
  378.8·378.5 (saved 511 / 418·417) vs off 1st 443.6 / 374.3·380.9 (saved 494 / 420·422);
  32 spp on 1st 818.8–864.4 / repeat 732.7–741.3 (saved 875 / 781·773) vs off 1st 803.9 /
  727.1·727.2 (saved 859 / 768·770); 64 spp on 1st 1565.8 / repeat 1489.4·1546.6 (saved 1618 /
  1536·1586) vs off 1st 1527.6 / 1439.8·1424.5 (saved 1585 / 1481·1466). BLAS cache saves
  **~136 ms** on the 2nd/3rd 32 spp still (864 → 728 ms GPU, ~16 %; 16 spp 460 → 379 ms; 64 spp
  1566 → 1489 ms). Denoise fixed overhead measured at 2 spp: 72.2 ms on vs 53.5 ms off → **~19 ms**
  (5 à-trous dispatches + guide buffers; < 3 % of a 32 spp still). 1920×1080 32 spp once:
  1739.2 / 1819 ms (first still incl. 178 BLAS builds; M16 was 1142 / 1248 ms before clouds +
  denoise).
- **Memory:** 20 s idle in Studio Render tab (PT mode, denoise row) flat at 478.6 MB private
  (spread 0.0 MB, WS 339.7 MB). Five consecutive F9 32 spp denoise-on stills: 459.5 MB before →
  935.9 → 935.5 → 951.6 → 951.6 → 951.6 MB → 817.8 MB settled after 2 s (bounded; transient
  acc + guides + 2 ping-pong = 5 × 16 B/px = 73.7 MB at 720p released per still, cached BLAS +
  geometry cache retained). Five F9 16 spp denoise on: 476.6 → 952.8 / 981.6 / 974.1 / 988.2 /
  974.3 → 819.4 MB settled. Geometry reload/clip remesh (`--batch` diorama_card → snow_postcard,
  16 spp, 1280×720): geometry cache rebuilt twice, BLAS rebuilt 15 then 178 (cache flushed),
  peak 932.6 MB, exit 0.
- **Captures (`captures/`):** `m21-pt-golden-32-dn.png` (golden view, 32 spp denoise on: clean
  snow/trees, crisp foliage/cutout silhouettes, puffy clouds through the haze);
  `m21-pt-golden-16-noisy.png` / `m21-pt-golden-16-dn.png` / `m21-denoise-ab.png` (2× crop
  side-by-side noisy vs denoised at 16 spp: grain strongly reduced, block/arch/foliage edges
  preserved); `m21-pt-diorama-mist.png` (diorama_card 1024×1024 gallery card: mist cloud sea under
  the floating island vs flat white in M16); `m21-pt-clouds-day.png` (`clean_daylight --elev 8`
  32 spp: volumetric puffy clouds with lit edges matching the raster deck); `m21-pt-night.png`
  (`starry_night --elev 16` 64 spp denoised: clean moonlit hubs, lantern pools, stars); 
  `m21-ui-render-pt.png` (Studio Render tab with Renderer `Path traced (DXR)`, DXR tier 1.2, PT
  samples 32, PT bounces 2, PT denoise On).
- **Known gaps (M21):** no OIDN/ML denoiser, no temporal reuse across stills, denoise is
  radiance-domain à-trous (no albedo demodulation); sky/clouds filtered only at steps ≤ 4 px and
  guided by cloud opacity; clouds are 14-step single-scatter march (no cloud shadows on terrain,
  no temporal cloud reprojection), mist ray march only for `dir.y < 0.03`; TLAS rebuilt per still
  (only per-mesh BLAS cached; any mesh revision flushes the whole cache); PT still lacks
  DOF/tilt-shift (disabled), micro-PBR derived normals, leaf-cluster self-shadowing fidelity,
  caustics, Beer-Lambert water absorption/refraction bending, underwater fog, lens-flare
  occlusion; guide + ping-pong buffers are RGBA32F (≈59 MB denoise transient at 720p, ≈237 MB at
  1080p, ≈1.3 GB at 4K with acc); live PT viewport not implemented (stills only).

## Finishing depth: custom `.vxshader` HLSL cards, `.cube` LUT, split toning, sharpen/clarity (M23)

Three finishing additions on top of the M19 effect cards, all driven by the same `LightRig` /
`QuickState` chain so they work in the live viewport, raster stills, DXR path-traced stills,
animation frames and batch renders.

### Custom `.vxshader` HLSL effect cards

**Drop-in folder.** `%LOCALAPPDATA%\Voxel\shaders\*.vxshader` by default; override with
`--shader-dir DIR` or env `VOXEL_SHADERS` (precedence CLI > env > default). Startup scans the
folder (sorted case-insensitively by file name, first 16 files = PSO slots 0..15), even with
`--no-settings`. Sample cards live in **`app/vxshader_samples/`** (`neon_heat.vxshader`,
`dream_glow.vxshader`, `lomo_frame.vxshader`) — each has a header comment documenting the
format; pick them with `--shader-dir app\vxshader_samples`.

**File format** (plain UTF-8 text). Directives are leading `//` comment lines before the first
non-comment line; the rest is an HLSL pixel shader body:

```hlsl
// @name Neon Heat
// @param intensity 0.0 1.0 0.6
// @param hue 0.0 1.0 0.35
float4 main(float2 uv : TEXCOORD0) : SV_Target {
    float4 src = g_src.Sample(g_samp, uv);   // graded LDR colour, sRGB-encoded 0..1 (a = coverage)
    float3 c = src.rgb;
    ...
    return float4(c, src.a);                 // write display-encoded colour straight through
}
```

- `// @name <display name>` — optional; falls back to the file stem.
- `// @param <id> <min> <max> <default>` — up to 4 params (id = short identifier, floats; min/max
  ordered automatically, a zero-width range widens to `min..min+1`, default clamps into range;
  malformed lines and params beyond 4 are ignored). Param values are **actual values** (not
  normalised 0..1) and may be negative.
- The app wraps the source with `vxshader_prelude()` + the body into a temp `.hlsl` and compiles
  it at runtime. Prelude contract:
  - `cbuffer CustomCard : register(b0)`: `g_res` (xy = viewport pixels, zw = 1/size),
    `g_time_amt` (x = time seconds, y = amount 0..1), `g_p0` (xyzw = the 4 declared params),
    `g_p1` (reserved 0), `g_col` (rgb = ink/outline colour sRGB, w = 1 custom flag), `g_extra`
    (x = aspect ratio, yzw reserved).
  - `Texture2D<float4> g_src : register(t0)` — graded LDR colour (sRGB-encoded 0..1; alpha =
    scene coverage for the Transparent backdrop) and `SamplerState g_samp : register(s0)`
    (linear, clamp).
  - Output is written in the same display-encoded space (the custom PSO targets the styled LDR
    target through a raw UNORM RTV view — zero colour-space math for authors; `fxaa_ps` then
    runs from the styled LDR target to the swapchain/still target even when FXAA is off).
  - Amount: the pass blends/does nothing at the app's level when amount ≤ 0.0005; authors blend
    their result with the source by `g_time_amt.y` (all three samples do).
  - Alpha: return `src.a` (or the sample's own alpha) to keep a transparent-backdrop matte;
    returning 1.0 makes the frame opaque (the default single-line contract
    `return float4(c, 1.0)` is fine for normal output).
- **Runtime compile** (`app/style.blood` `compile_vxshader`): locates dxc via `find_dxc()` —
  `VOXEL_DXC` env → `dxc` on PATH → newest `C:\Program Files (x86)\Windows Kits\10\bin\<ver>\x64\dxc.exe`
  (numeric dotted version order, then `C:\Program Files\Windows Kits\...`). Runs
  `dxc -T ps_6_0 -E main -O3 -Qstrip_debug -Qstrip_reflect -Fo <tmp>.dxil <tmp>.hlsl` through
  `std.sys.Process` (argv, no shell, captured stdout/stderr), reads the DXIL bytes (validated
  DXBC magic), removes both temp files (`%TEMP%\voxel_vxshader_<tag>.*`). On failure the first
  line of dxc stderr/stdout is kept (temp path stripped, ~200 bytes, `" (dxc exit)"` suffix),
  e.g. `17:19: error: use of undeclared identifier 'oops_this_does_not_exist' (dxc exit)`, or
  `dxc not found (set VOXEL_DXC or install the Windows SDK)`.
- **Registration / errors**: compiled DXIL → `App.register_custom_style(slot, dxil)` →
  `vx_style_register_custom` (see `gpu/README.md`: own root signature + `custom_pso[slot]`,
  `B8G8R8A8_UNORM` RTV, custom fullscreen VS). Failures never abort the app: failed cards stay
  in the list with `compiled = false` and their error, are listed in the Studio Card cycle as
  `Custom: <name> (error)` (selecting them runs no custom pass; the built-in card is off),
  appear in a `Shader error` info row and are logged as `vxshader <file>: <error>` lines at
  startup/reload. Startup prints `custom cards: N from <dir> (Custom cards: L loaded (M failed))`.
- **State**: `QuickState.custom_cards: Vec<CustomCard>` (name, file, stem, params, default
  values, compiled, error, slot, prebuilt `label` "Custom: <name>" and `short`), `style_custom`
  (-1 none, else index into `custom_cards`), `style_param..style_param4` = params 0..3 actual
  values, `custom_info_txt` / `custom_error_txt` cached strings. `current_rig()` stamps
  `style_custom` (slot) and clears `style_kind` when a custom card is selected; a built-in card
  selection clears `style_custom` and vice-versa. `rig_to_params` maps `style_custom` →
  `SceneParams.style_custom_slot = slot + 1`. Recipes and `Reset all settings` reset the card to
  None (custom selection cleared); look/filter/FX changes keep it. Custom card selection and
  per-card values are **not persisted** in settings.json (gap).
- **Studio → Finishing → Effect card** (M23): Card cycle now runs built-ins 0..8 then every
  loaded custom card (`style_card_pos`/`style_card_total`/`style_cycle_card_custom`), prev from
  None wraps to the last custom card. With a custom card active the section shows Strength, one
  slider per declared param (`CID_T_STYLE_CUST0..3`, dynamic label = `@param` id, min/max from
  the header, value = actual value, double-click resets to default), the Param-hint row listing
  `id value · …`, the Active summary (`Name · 0.80`, plus ` (error)` if failed), a **Reload
  custom cards** button (re-scans + recompiles + re-registers, keeps the selected card when its
  stem still exists, logs the new summary/errors), `Custom cards` info row
  (`Custom cards: 3 loaded (1 failed)`) and, when any failed, a `Shader error` row with the
  first failure. Built-in cards keep their old rows (Strength, Param, hint, Outline for
  Cel/Sketch).
- **CLI**: `--style hlsl:<name>[,AMOUNT[,P0[,P1[,P2[,P3]]]]]` (alias `custom:<name>`) — `name`
  matches `@name`, file stem or file name case-insensitively (exact first, then substring);
  `AMOUNT` clamps 0..1; params are actual values clamped -64..64. Precedence `--style` > recipe >
  settings > none. Unknown name prints the available card list and exits 2; a card that failed
  to compile logs its error and still renders (no custom pass). `--shader-dir DIR` overrides
  the folder.
- **Samples** (`app/vxshader_samples/`): `neon_heat` (heat-hue ramp + 4-tap bright-ridge glow;
  params `intensity` 0..1/0.6, `hue` 0..1/0.35, `glow` 0..1/0.5), `dream_glow` (8+4 ring taps
  soft glow + tint + separation; `radius` 1..16/6, `softness` 0..1/0.55, `tint` 0..1/0.35),
  `lomo_frame` (aspect-corrected vignette + S-curve contrast + warm/cool shift + faded blacks;
  `vignette` 0..1/0.65, `contrast` 0..1/0.40, `warmth` 0..1/0.45, `fade` 0..1/0.12).

### `.cube` 3D LUT import

- **Parser** (`parse_cube_lut`, pure/tested): requires `LUT_3D_SIZE N` (2..64; rounded integer,
  duplicate rejected), optional `TITLE "..."` (quotes stripped, unquoted kept), `DOMAIN_MIN` /
  `DOMAIN_MAX r g b` (defaults 0..1, max must exceed min per channel), skips blank lines, `#`
  comments and unknown keyword lines, then expects exactly N³ `r g b` float lines (red varies
  fastest, then green, then blue) with clear line-numbered errors; `LUT_1D_SIZE` rejected
  ("3D .cube only"), NaN/Inf values rejected, wrong counts rejected. `cube_lut_to_rgba8` maps
  each triple through the domain into RGBA8 (clamped 0..1, `+0.5` rounding, alpha 255) in the
  native strip order (row = `b*N + g`, column = `r`).
- **Flags**: `--lut PATH|off` (an explicit existing path, or a file name/stem in the LUT folder;
  unknown → error + exit 2), `--lut-strength S` 0..1 (default 1.0), `--lut-dir DIR` (default
  `%LOCALAPPDATA%\Voxel\luts`). Samples: **`app/luts/teal_orange.cube`, `warm_film.cube`,
  `bleach_cool.cube`** (17³, analytic display-referred transforms, ~106 KB each; use
  `--lut-dir app\luts`).
- **App flow**: startup scans the LUT folder (`*.cube`, sorted), resolves CLI > settings
  `lut_name` > None, `sync_lut()` parses + uploads via `App.set_lut` when the selected path
  differs from the uploaded one (logs `lut: loaded <file> (size N)` or `lut <file>: <error>`
  and clears the bound LUT on failure, app stays alive). The main loop re-syncs when the cycle
  index changes and handles the Studio **Reload LUTs** button (re-scan, keep the current file
  when present). The LUT is app-global GPU state (SRV 77 / post `t5`), so it applies to live
  frames, raster stills, PT stills, animation frames and batches.
- **Shader**: composite applies the LUT after warmth/tint + underwater tint and before vignette
  (display-referred: `enc = linear_to_srgb(c)` → manual trilinear from two slice samples of the
  `N x N*N` strip → `lerp(enc, lut, lut_strength)` → `srgb_to_linear`); skipped when
  `lut_strength <= 0.0005` (byte-identical baseline).
- **Studio → Finishing → LUT** section: LUT cycle (`None` + `.cube` files), LUT strength slider
  (shown when a LUT is selected; double-click resets to 1.0), Reload LUTs button, LUT files info
  row (`<file>.cube · N file(s)` or `LUT: none (N files)`). Active-effects/rig flow unchanged
  (LUT is independent of look/filter/FX).
- **Settings**: `lut_name` (file name; trimmed), `lut_strength` (0..1). `--lut` overrides
  `lut_name`; `--lut-strength` overrides `lut_strength`.

### Split toning + sharpen / clarity

- **Split toning** (composite, after saturation/mono, before warmth/tint):
  `l = luma(c)`, `sb = clamp(split_balance, 0.05, 0.95)`, shadow weight
  `w_sh = 1 - smoothstep(0, sb, l)`, highlight weight `w_hi = smoothstep(sb, 1, l)`,
  `c *= lerp(1, shadow_tint * 2, w_sh * split_strength) * lerp(1, highlight_tint * 2, w_hi * split_strength)`
  (tint 0.5 = neutral; skipped when strength ≤ 0.0005). Presets (`app/style.blood`):
  shadow Off/Teal/Blue/Purple/Warm brown (`split_shadow_rgb`: (0.5,0.5,0.5), (0.10,0.55,0.62),
  (0.18,0.36,0.72), (0.42,0.28,0.68), (0.62,0.42,0.30)); highlight Off/Warm/Cream/Cool
  ((0.5,0.5,0.5), (0.70,0.52,0.32), (0.72,0.65,0.50), (0.40,0.55,0.72)).
- **Sharpen / clarity** (composite on the linear HDR scene after DOF/tilt-shift, before
  particles/tonemap; skipped when both ≤ 0.0005): sharpen = 9-tap unsharp mask
  (`hdr += (hdr - 3×3avg) * sharpen * 0.55`), clarity = 8-tap ring local contrast at radius
  10 px × height/720 (`hdr += (hdr - ring) * clarity * 0.30`). Kept deliberate/subtle at 1.0.
- **Studio → Finishing → Split toning & detail** section: Shadow tint cycle, Highlight tint cycle,
  Split balance slider (0.2..0.8, default 0.5), Split strength slider (0..1, default 0.6),
  Sharpen slider (0..1, default 0), Clarity slider (0..1, default 0). Switching a tint on lifts a
  zero strength to 0.6. Double-click resets each slider to its default.
- **CLI**: `--split-shadow off|teal|blue|purple|warm`, `--split-highlight off|warm|cream|cool`,
  `--split-strength S` (0..1), `--split-balance B` (clamped 0.2..0.8), `--sharpen S`,
  `--clarity S`; bad values exit 2. CLI wins over settings; recipes don't touch them.
- **Settings**: `split_shadow` / `split_highlight` (preset indices, wrapped), `split_strength`
  (0..1), `split_balance` (0.2..0.8), `sharpen` (0..1), `clarity` (0..1). `Reset all settings`
  resets the whole grade tail (`grade_reset`).
- **ABI**: `SceneParams` tail (656 B total): `style_param3` @576, `style_param4` @580,
  `style_custom_slot` @584, `lut_strength` @588, `split_strength` @592, `split_balance` @596,
  `shadow_tint[3]` @600, `highlight_tint[3]` @612, `sharpen` @624, `clarity` @628.

### Verification (CardyCraft "Christmas Island", radius 5 unless noted, RTX 3060 Laptop)

- `blood check gpu app` ok; `blood lint gpu app` 0 findings; **221 workspace tests** (+5 M23
  tests: vxshader header/wrapper/dxc lookup, `--style hlsl:` args, custom card selection/cycle/
  rig stamping/Studio rows+sliders/summaries/resolve, `.cube` parser/domain/error/RGBA8 strip,
  LUT + split tone + sharpen/clarity cycles/sliders/rig/settings); `blood build app.main -o
  target\voxel.exe` ok.
- Runtime dxc compile: 3 sample cards -> `custom cards: 3 ... (3 loaded (0 failed))`; bad card
  `oops.vxshader` -> `vxshader oops.vxshader: 17:19: error: use of undeclared identifier
  'oops_this_does_not_exist' (dxc exit)` with the other cards still loading and the still saved
  (exit 0); `--style hlsl:broken` keeps the app alive and renders without the custom pass;
  `--style hlsl:nope` prints the available list and exits 2. Custom PSO creation required a
  dedicated custom VS (`custom_vs` in `post.hlsl`: uv @0, SV_Position @1) so the minimal
  `float2 uv : TEXCOORD0` user PS input signature matches (stage-linkage error with `post_vs`).
- Still/live: `--frames 60` with `neon_heat` + `teal_orange.cube` exit 0 (156 fps at 960×540
  smoke, 0.38 s for 60 frames); `VX_D3D12_DEBUG=1 VX_LOG=1` still + 30-frame live with custom
  card + LUT + split + sharpen + clarity: **0 errors**, only the pre-existing
  `ClearRenderTargetView` "no clear value" warnings (same warnings as the no-card baseline, 1
  per frame). No-feature baseline is byte-identical: `--style off --lut off` MD5 equals the
  plain still (`--clock 2.0`); LUT and custom card stills differ as expected.
- PT + JPG + transparent: DXR 16 spp + denoise still with `neon_heat` + `warm_film.cube` saved
  in 531 ms; JPG (quality 90) with `lomo_frame` + `bleach_cool.cube`; transparent PNG with
  `neon_heat` + `teal_orange.cube` (samples return `src.a`, sky alpha 0 / world alpha 255
  preserved through the custom pass + FXAA).
- Memory flat 20 s idle (`target\m23-mem-test.ps1`): world mode with custom card + LUT + split
  tone + sharpen + clarity active 419.0 → 418.9 MB (spread 0.1 MB), Studio Finishing 406.5 →
  406.4 MB (spread 0.1 MB), both WM_CLOSE exit 0, no leftover voxel/dxc processes.
- Scripted Studio test `target\m23-ui-test.ps1` (temp shader dir with 3 samples + 1 broken card,
  Studio dark 1280×960, `--style hlsl:neon_heat,0.8,0.9,0.4 --lut teal_orange`): Finishing tab
  capture shows Custom: Neon Heat, Strength 0.80, dynamic param sliders intensity 0.90 / hue
  0.40 / glow 0.50, Param hint, Active `Neon Heat · 0.80`, Reload custom cards, `Custom cards:
  3 loaded (1 failed)`, Shader error row, LUT `teal_orange` + LUT strength 1.00, Reload LUTs,
  LUT files, Split toning & detail rows; fixing `oops.vxshader` and clicking **Reload custom
  cards** logs `custom cards: 4 ... (4 loaded (0 failed))` live (runner recompiled + registered
  without restart) and the error row disappears; prev-arrow on the Card cycle selects
  `Custom: Lomo Frame` (4 param sliders, live view styled + LUT); F9 saves a 1280×720 still;
  WM_CLOSE exit 0; no leftover processes.

### Captures (`captures\`)

- `m23-lut-before.png` vs `m23-lut-teal-orange.png` — A/B of `teal_orange.cube` (teal shadows,
  warm highlights) vs the untouched Golden Hour baseline.
- `m23-custom-neon.png` — `--style "hlsl:neon_heat,0.8,0.9,0.4"` (heat-hue shift + glow).
- `m23-custom-glow.png` — `--style "hlsl:dream_glow,0.72,6,0.5,0.3"` (soft ring-tap glow).
- `m23-pt-custom.png` — DXR 16 spp + denoise still with `neon_heat` + `warm_film.cube`.
- `m23-split-tone.png` — `--split-shadow teal --split-highlight warm --split-strength 0.8`.
- `m23-sharpen.png` — `--sharpen 0.8 --clarity 0.7`.
- `m23-ui-finishing.png` — live Studio Finishing tab (custom card + param sliders + info/error
  rows + Reload button + LUT rows + split/detail rows) over the styled view.
- `m23-ui-finishing-reloaded.png` (error cleared after Reload), `m23-ui-finishing-cycle.png`
  (Card cycle prev → Custom: Lomo Frame), `m23-ui-still.png` (F9 still from the scripted run).

### Known gaps / notes (M23)

- No per-card param persistence or custom-card selection persistence in settings.json (a custom
  card must be re-picked after restart or via `--style hlsl:`); custom cards are session state.
- Up to 16 custom cards (PSO slots 0..15, first 16 files alphabetically); no hot-reload watcher
  (use the Reload button), no per-card error line beyond the first failure in Studio (all lines
  are printed to stdout), no include/import or extra textures for author shaders (only `g_src`,
  `g_samp` and the CustomCard cbuffer), single pass only, no shader reflection-driven UI (params
  come from the `@param` header only), no sandboxing of HLSL (dxc compiles arbitrary code).
- Runtime dxc must exist (Windows SDK / PATH / `VOXEL_DXC`); without it cards fail with
  "dxc not found" while built-ins and LUTs still work. Compile cost ~50–150 ms per card at
  startup/reload (3 samples ~0.2 s).
- Custom cards always go through `ldr_styled` → `fxaa_ps` (even with FXAA off); the author must
  return `g_src`'s alpha to preserve a Transparent matte; `g_col` ink + amount are passed but
  the card decides how to use them (`g_p1` is reserved).
- LUT: single LUT at a time, 3D `.cube` only (2..64; no 1D shaper LUTs, no `.3dl`/`.png` LUTs,
  no per-channel curves/HSL editor), no auto-select of 1D+3D combos, `.cube` DOMAIN is mapped
  linearly into 0..1 RGBA8 (no out-of-domain extrapolation), LUT lookup is manual trilinear in
  sRGB-encoded space (display-referred; not applied to alpha), LUT files are not copied into the
  app data folder automatically (put them in `%LOCALAPPDATA%\Voxel\luts` or pass a path), and the
  Studio LUT cycle rebuilds labels from the folder scan only on Reload.
- Split toning uses two tint colours + luma balance only (no per-range colour wheels, hue
  rotation, or separate midtone control); sharpen/clarity are single-strength unsharp masks
  (no radius/exposure/threshold controls, no lens blur/dirt/overlay images); no before/after
  `V` toggle yet.

## Legacy asset synthesis (M24)

Legacy 1.8-1.12.2 worlds (`DataVersion < 1519`) decode through `anvil`'s legacy numeric section
path and flatten `(id, meta)` to modern block-state names (`anvil/flatten.blood`), but the
client jar uses the legacy `textures/blocks/*.png` layout (no modern `textures/block/` and only
1.8.9's old-style blockstates/models). `mcdata/legacy_assets.blood` synthesizes modern-format
assets in memory so the normal `mesh.bake_registry` path renders them; the modern path is
untouched.

- **Jar choice for legacy worlds:** `resolve_world_jar(version_name, data_version)` keeps the
  modern rule (exact version -> newest same-series jar -> newest `1.20*` -> any). For legacy
  worlds (`data_version > 0 && data_version < anvil.DV_FLATTENED`) it first tries the newest
  installed legacy-series jar: `1.12`, `1.11`, `1.10`, `1.9`, `1.8` (so a 1.8.9 world or a
  1.12.2 world without a 1.12 jar picks `1.8.9\1.8.9.jar`), then falls back to `1.20*`/any.
  `--jar PATH` still overrides. `home_assets_line` uses the same rule.
- **Hook:** `load_region` runs `augment_pack_for_legacy(mut pack, rs.registry, rs.legacy_assets)`
  right after chunk decode + registry interning and before material-rule resolution / the bake
  (`RegionState.legacy_assets` = policy 0 auto / 1 on / 2 off, set from `--legacy-assets`;
  `legacy_augmented` skips re-augmentation on streaming reloads/remeshes; `legacy_line` carries
  the report lines into `commit_world`'s load report; reset per world in `commit_world`). Only
  the unique block names actually present in the loaded region are synthesized, so the pack
  gain is proportional to the world.
- **Report lines** (legacy packs only; modern packs print nothing extra):
  `assets: legacy pack layout (synthesized 160 models, 123 textures)` and
  `legacy assets: 1.8-1.12 jar -> 91 blockstates, 160 models, 123 textures synthesized (0 unmapped names)`
  (+ `legacy unmapped: ...` listing up to 12 names when any are unmapped; air is skipped).
- **`--legacy-assets MODE`:** `auto` (default) applies `mcdata.augment_legacy_pack` (legacy
  layout only); `on` applies `augment_legacy_pack_forced` whenever legacy textures exist (also
  works for mixed packs); `off` disables synthesis (legacy world shows the previous behaviour:
  old 1.8.9 blockstates bake what they can, renamed blocks are magenta fallback + listed in
  `missing models`). Invalid values exit 2.
- **Fixture world:** `anvil/legacy_fixture_tests.blood` writes a synthetic 1.8.9 world
  (`level.dat`: LevelName "Legacy Test 1.8.9", DataVersion 47, Version.Id 47/Name 1.8.9, spawn
  72/65/72; `region/r.0.0.mca`: 81 chunks (0..8, 0..8) x 5 legacy numeric sections, gzip level +
  zlib chunks). Regenerate with:
  `$env:VOXEL_LEGACY_FIXTURE_DIR='C:\Users\Abraham\AppData\Local\Temp\opencode\legacy-world'; blood test 'anvil.legacy 1.8.9 fixture world (VOXEL_LEGACY_FIXTURE_DIR)'`
  (without the env var the test is a guarded no-op; a second test decodes a small synthetic 1.8.9
  chunk through `chunk_layout` / `decode_sections`). The scene covers: grass/dirt/stone ground,
  stone-slab path, oak fence ring + fence gate, house (stone-brick floor/base, oak plank walls,
  oak log corners, glass/glass-pane/light-blue stained-glass windows, spruce stair gable roof
  with plank fill, brick chimney + slab cap, blue/white wool awning + fence posts, crafting
  table, furnaces (lit/unlit), bookshelves, carpets, glowstone, torches, wall torches, carved
  pumpkin, jack-o'-lantern), pond (single-level water, sand/clay/red-sand shore, sugar cane,
  lily pads, prismarine + sea-lantern lamp), ice/packed-ice patch, farmland + wheat/carrots/
  potatoes, flowers/grass/ferns/double plants/saplings/dead bush, snow layers + snow blocks
  around a spruce tree, oak/birch trees, obsidian/lapis/diamond/gold/iron/emerald pillar +
  quartz pillar + netherrack/fire/soul sand, sandstone accents, cacti.
- **Verified (2026-12-23):** `blood test` 231 workspace tests green (8 new `legacy_assets_tests`,
  2 new `legacy_fixture_tests`), `blood lint mcdata anvil app` 0 findings, `blood check` ok.
  Legacy render (`--world <fixture> --no-settings --headless --preset golden_hour --elev 22
  --render captures\m24-legacy-189.png --size 1280x720`): jar resolves to `1.8.9\1.8.9.jar`,
  `assets: legacy pack layout (synthesized 160 models, 123 textures)`,
  `legacy assets: 1.8-1.12 jar -> 91 blockstates, 160 models, 123 textures synthesized (0 unmapped names)`,
  81 chunks / 405 sections / 337 non-empty, 107 states (46 opaque cubes, 42 cutout, 6
  translucent), 90,379 quads, 136 translucent quads (5 meshes), 111 texture layers (0 missing),
  **0 missing models**, 11 emissive blocks (5 torches, 2 wall torches, glowstone, jack-o'-lantern,
  sea lantern, fire), 49 water blocks (level Y 64.0), 12 metal blocks, decode 71 ms / bake 2 ms /
  mesh 8 ms / upload 101 ms, exit 0. `--frames 60` smoke exits 0. `--legacy-assets off`:
  58 layers, 45 missing models (`minecraft:grass_block`, `oak_fence`, `snow_block`,
  `stone_bricks`, ...), capture `captures\m24-legacy-189-off.png`. `--legacy-assets on`: same
  result as auto on the legacy world. Night capture `captures\m24-legacy-189-night.png`
  (`--preset starry_night --elev 16`): sea lantern, torches/wall torches, jack-o'-lantern and
  nether fire light the house/pond/snow patch. Idle memory: legacy world 307.5 MB private flat
  over 20 s (11 samples at 2 s, spread 0.0 MB), WM_CLOSE exit 0.
- **Modern unchanged:** CardyCraft radius 5 (`--preset golden_hour --elev 22`) picks the 1.20.4
  jar, prints no legacy/asset lines, 121 chunks, 889,845 quads, 6,920 translucent quads (57
  meshes), 118 texture layers (0 missing), 0 missing models, 64 lights (identical to the
  pre-M24 numbers in docs/PROGRESS.md).
- **Captures:** `captures\m24-legacy-189.png` (golden hour, elev 22: full legacy house/garden/
  pond/snow patch/fence/pillar scene with legacy 1.8.9 textures, no magenta), `captures\m24-legacy-189-night.png`
  (starry night, elev 16: emissive torches/sea lantern/jack-o'-lantern/fire), `captures\m24-legacy-189-off.png`
  (synthesis disabled: magenta fallbacks and 45 missing models).
- **Known gaps:** legacy states carry no connection properties, so fences render posts + rails
  in all four directions (multipart without `when`), walls render as posts, and glass panes /
  iron bars / stained glass panes render as textured cubes (glass blocks); stairs bake only the
  straight shape geometry (inner/outer shape keys map to it) and fence gates ignore `open`/
  `in_wall`; doors, trapdoors, chests/ender chests/trapped chests, signs, banners, skulls, beds,
  flower pots, brewing stands, enchanting tables, anvils, beacons, cakes, cauldrons, jukeboxes,
  note blocks, spawners, redstone wire, repeaters, comparators, rails, pistons,
  dispenser/dropper/hopper, buttons, pressure plates, levers, tripwire, daylight detectors,
  cocoa, chorus plants and shulker boxes are unmapped and fall back to magenta + `missed` (and
  are listed in `legacy unmapped`); water/lava are full-cube
  blocks (no flow/level heights) with their legacy colours untinted; legacy animated strips are
  decoded as their first 16x16 frame; biome tints follow the modern colormap with the pack's own
  legacy colormaps (1.8.9 jar has no biome JSONs, so every biome uses the default climate);
  1.12-only blocks whose legacy textures are absent from the installed jar (concrete, concrete
  powder, glazed terracotta) are reported as missed; 1.8.9 lacks textures for some 1.9-1.12
  blocks (red nether bricks, bone block, end stone bricks, magma, frosted ice, beetroots,
  nether wart block), which likewise land in `missed` unless a 1.12.2 jar with textures is
  installed.

## 3D FX emitter layers (M25, 2026-12-23)

World-space HDR particles — the painted sparks and floating lights, made real. Emitters are
placed in the world, rendered into the HDR RGBA16F scene pass by the native FX PSO
(`gpu/shaders/fx.hlsl`, depth-tested against the world, additive, pre-exposure), so bloom, DOF
(soft bokeh discs on out-of-focus orbs), tilt-shift, the lens flare / star filter and ACES pick
them up; world geometry occludes them via the scene depth buffer.

### Model (`app/fx.blood`, pure, tested)

- **Kinds:** `FxKind.Sparks` (gravity-arced rising ember/welding streaks) and `FxKind.Orbs`
  (slow drifting glowing points — fireflies/orbs/fairy dust).
- **Presets (`FX_PRESETS`, 7; `fx_preset_count() == 7`):**

  | Preset | Kind | Radius | Count | Size | Speed | Gravity | Lifetime | Wander | Twinkle | Streak | Colour | Intensity |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|
  | Ember burst | Sparks | 0.40 | 96 | 0.065 | 3.4 | -3.2 | 1.5 | 0.12 | 0.35 | 0.55 | Warm embers | 6.0 |
  | Campfire sparks | Sparks | 0.50 | 140 | 0.055 | 2.8 | -2.0 | 2.2 | 0.16 | 0.50 | 0.35 | Orange | 5.0 |
  | Magic sparkle | Sparks | 1.60 | 120 | 0.070 | 1.5 | -0.35 | 2.6 | 0.30 | 0.85 | 0.10 | Teal magic | 7.0 |
  | Welding spray | Sparks | 0.20 | 110 | 0.050 | 7.0 | -7.0 | 1.0 | 0.05 | 0.15 | 0.90 | White-hot | 8.0 |
  | Fireflies | Orbs | 5.0 | 40 | 0.11 | 0.55 | 0 | 1.0 | 0.85 | 0.90 | 0 | Custom [0.82,1.0,0.36] | 6.0 |
  | Floating orbs | Orbs | 6.0 | 28 | 0.30 | 0.35 | 0 | 1.0 | 0.70 | 0.35 | 0 | Gold | 5.0 |
  | Fairy dust | Orbs | 3.5 | 90 | 0.085 | 0.75 | 0 | 1.0 | 0.90 | 0.80 | 0 | Pink | 6.5 |

  Radius = spark spawn sphere / orb orbit radius (blocks), size = particle world half-size,
  speed = spark launch speed / orb drift speed, gravity = spark vertical acceleration
  (blocks/s², negative falls), wander = spark turbulence / orb wander amount, twinkle = spark
  flicker / orb blink, streak = spark velocity-stretch amount, intensity = HDR multiplier.
  `fx_preset_index_of` accepts ids, display names and short aliases (`campfire`, `magic`,
  `welding`, `firefly`, `orbs`, `fairy`, `ember`); `fx_preset_cycle_id` cycles within the kind
  (Sparks: Ember burst → Campfire sparks → Magic sparkle → Welding spray → Ember burst; Orbs:
  Fireflies → Floating orbs → Fairy dust → Fireflies) in both directions.
- **Colour cycle (8):** Warm embers, White-hot, Orange, Gold, Teal magic, Violet, Cyan, Pink
  (`FX_COLOR_NAMES`/`FX_COLOR_RGB`; Fireflies start on "Custom" because its yellow-green is not
  in the table).
- **Ranges (`fx_clamp_inst`):** radius 0.2..8, count 8..512, size 0.05..1.5, speed 0..10,
  gravity -10..4, lifetime 0.3..8, wander 0..1, twinkle 0..1, streak 0..1, intensity 0.5..20,
  colour channels 0..1, position x/z ±30,000,000 and y -4096..8192. `fx_to_gpu` maps an instance
  to `gpu.FxEmitter` (seed = 1 + index * 7.31; orbs send gravity 0, lifetime 1, streak 0);
  `fx_fill_gpu` fills the hoisted 16-slot stack array used by `App.set_fx_emitters`, zeroing
  unused slots and trimming counts to the 4096-particle budget (allocation-free).
- **List state on `QuickState`:** `fx_emitters: Vec<FxEmitterInst>` (max 16), `fx_sel: i64`
  (-1 = none), `fx_place_armed`, `fx_pick_pending`, `fx_pick_mx`/`fx_pick_my`, cached
  `fx_labels` ("<Preset> · x,y,z"), `fx_info_label` ("N emitters · M particles (max 16 / 4096)")
  and `fx_pick_label` (rebuilt only by `fx_refresh` on edits — never per frame).
- **Placement helpers:** `fx_focus_pos(q)` = Orbit/Iso pivot, or Fly position + 6 blocks along
  the look direction; `fx_pick_position(hit)` = block centre + 0.5 on every axis (clamped);
  `apply_fx_pick` casts `camera_pick_ray` through the stored mouse position, `raycast_blocks`
  over the loaded chunks and moves the selected emitter to the hit block (a miss keeps the
  emitter, stays armed and toasts "No block under the cursor — try again (Esc cancels)").

### Native pipeline (`gpu/native/vx_gpu.c`, `gpu/shaders/fx.hlsl`)

- PSO created lazily on the first `vx_fx_draw` with pending emitters: one `b0` root-constant
  block (52 dwords = emitter params + camera basis/aspect/height/time + `view_proj`), no input
  layout (procedural quad from `SV_VertexID` 0..5, particle = `SV_InstanceID`,
  `DrawInstanced(6, count)`), RGBA16F HDR target, additive ONE/ONE blend, depth test LESS with
  depth write off (works with the writable DSV after opaque draws and the read-only
  `DEPTH_READ` DSV after translucent water draws). `vx_fx_draw(handle, time_seconds)` draws
  after the translucent meshes and before `vx_scene_end`; with no pending emitters it is a no-op
  (no PSO, no draw call, no state change). `VX_STATS_FLAG_FX = 0x400` / `gpu.Stats.fx` reports
  the PSO once created. See `gpu/README.md` ("3D FX emitter PSO") for the shader math.
- Motion is closed-form and deterministic from `time_seconds` + a hash of the particle index and
  emitter seed: sparks arc with fixed air drag 0.5, turbulence, shrink, a white-hot → colour →
  ember ramp, twinkle flicker and velocity-aligned streak quads; orbs drift with 3-axis wander,
  breathe ±15% and blink with a squared-sine pulse. The PS outputs additive
  `colour * alpha * radial_falloff` with alpha 0 (scene coverage alpha untouched).
- **Live loop (`app.blood`):** while `q.fx_emitters` is non-empty each frame `fx_fill_gpu`
  fills a hoisted `[gpu.FxEmitter; 16]` stack array, `app.set_fx_emitters(...)` uploads it
  (CPU list copy only) and after the translucent `draw_mesh_blend` loop `app.draw_fx(elapsed_s)`
  issues the particle draws before `end_scene`. When the last emitter is deleted the pending
  list is cleared once; with zero emitters no FFI call, PSO or draw happens.
- **Stills / still paths:** `vx_still_render` draws the pending emitter list itself at
  `params->time_seconds` right after the sorted translucent draws (raster branch, step 3b), so
  F9 / Render 4K / CLI `--render` / batch / in-app animation frames (which route through the
  shared still pipeline) all include emitters; deterministic `--clock` stills place particles
  deterministically. **DXR path-traced stills skip the FX pass** (documented gap).

### Studio UI (Finishing tab → `FX emitters`)

Section placed after `LUT` (before `Split toning & detail`), with rows built in the fixed
`StudioRows` table (capped 128; worst case ~82 rows on the Finishing tab):

- **Info row (2-line):** "FX emitters" / "N emitters · M particles (max 16 / 4096)".
- **Add buttons (2×2):** `+ Sparks` (Ember burst), `+ Fireflies`, `+ Orbs` (Floating orbs),
  `+ Magic` (Magic sparkle) — each adds the emitter at the current focus (`fx_add_at_focus`),
  selects it and bumps `settings_rev`; adding past 16 shows a toast and is ignored.
- **Emitter list:** up to 8 visible rows; each row is a select button showing the cached label
  ("Ember burst · 499,68,899", active highlight while selected) plus a `×` delete button. With
  more than 8 emitters an info row reads "Showing: first 8 of N — delete some to edit the rest".
- **Selected emitter editor:** info row `Place` ("<Preset> at (x, y, z)" or the armed hint),
  `Place in viewport` button (arms/toggles placement; active accent while armed), `Preset`
  cycle (within the emitter's kind, re-applies the preset's parameters and colour but keeps the
  position), `Colour` cycle (8-entry table), then sliders `Radius`, `Count`, `Size`, `Speed`,
  `Gravity`, `Lifetime` (sparks only), `Intensity`, `Twinkle` (orbs hide Gravity and Lifetime).
  Sliders clamp on set, round Count to whole particles and double-click reset to the selected
  preset's default. `Clear emitters` (shown when the list is non-empty) removes all emitters.
- **Place flow:** click `Place in viewport` (toast "Place in viewport: click a block (Esc
  cancels)"; hint row shows the same text), then left-click a block in the world viewport — the
  next frame drains `fx_pick_pending` through `apply_fx_pick` (voxel DDA pick ray through the
  stored click position), moves the selected emitter to the clicked block centre + 0.5, disarms
  and toasts "Placed <Preset> at (x, y, z)". `Esc` or clicking `Place in viewport` again
  cancels.
- **Rendering:** all labels are cached on `QuickState` (`fx_labels`, `fx_info_label`,
  `fx_pick_label`, `fx_info_label` etc. refreshed by `fx_refresh` only on edits); the FX slider
  ids (1001..1008) use the extended 128-slot `fmt_cached` table (no per-frame string building,
  no per-frame allocations).

### CLI (`app.blood` / `parse_fx_emitter_arg`)

- `--fx-emitter SPEC` repeatable (up to 16; more exits 2). SPEC:
  `KIND:PRESET,X,Y,Z[,COUNT[,SIZE[,SPEED]]]` — e.g. `--fx-emitter "fireflies,500,71,900"`,
  `--fx-emitter "sparks:campfire,499,72,899,120"`, `--fx-emitter "sparks,500,70,900"` (kind
  alone picks Ember burst / Fireflies), preset id or display name / alias alone
  (`"Fairy dust,500,71,900"`, `"magic,500,70,900"`). COUNT 8..512, SIZE 0.05..1.5, SPEED 0..10;
  positions clamp to the world position range; unknown kind/preset, kind/preset mismatch
  (`sparks:fireflies`), bad numbers or out-of-range overrides print an error and exit 2.
- `--no-fx-emitters` ignores emitters saved in settings.json (explicit `--fx-emitter` specs
  still apply). Explicit `--fx-emitter` specs override the saved list entirely. The startup log
  prints `fx emitters: N from --fx-emitter` / `fx emitters: N from settings`.
- `--no-settings` skips loading/saving the emitter list like all other persisted settings.

### Settings (`settings.json`)

`AppSettings.fx_emitters: Vec<FxEmitterSave>` (flat scalar record: kind "sparks"/"orbs",
preset id, px/py/pz, radius, count, size, speed, gravity, lifetime, wander, twinkle, streak,
color_r/g/b, intensity, color_preset). `QuickState.to_settings()` snapshots the list; startup
restores it through `normalize_settings` → `fx_normalize_saves` (heals missing/zero fields from
the preset, clamps ranges, caps at 16 emitters and the 4096-particle budget) → `fx_load_saves`
(first emitter selected). Old files without the key decode to an empty list; corrupt field
types fall back to defaults. Saves happen on `settings_rev` changes (any FX edit bumps it) and
on exit; `--no-settings` disables persistence.

### Verification (CardyCraft "Christmas Island" 1.20.1, radius 5 unless noted, RTX 3060 Laptop)

- **Tests:** 236 workspace tests green (5 new `m25 fx ...` tests: presets/kinds/ranges/colours/
  cycles; clamping + `fx_to_gpu` mapping + 4096 budget + `fx_fill_gpu`; `--fx-emitter` parser
  valid/invalid; list editing + Studio FX section rows/buttons/cycles/sliders/pick arming/fly
  focus; pick placement over a synthetic solid chunk + miss path + settings round-trip,
  corruption healing, 16-emitter / 4096-particle normalization). `blood check gpu app` ok,
  `blood lint gpu app` 0 findings, `blood build app -o target/voxel.exe --release` ok.
- **Smoke:** `--frames 60 --headless` with 5 emitters exit 0 (134.8 fps vs 141.6 fps without);
  `--frames 120` with 6 emitters / 1000 particles `avg 140.7-149.9 fps` vs `149.3-150.5 fps`
  without (CPU frame ~0.6-0.8 ms). `VX_D3D12_DEBUG=1 --frames 20` with sparks + orbs: 20
  pre-existing ClearRenderTargetView warnings, **0 errors**; no new messages from the FX PSO or
  depth state. No-emitter still `m25-fx-orbs`-style baseline PNG SHA-256 matches the pre-change
  build byte-for-byte (311f87e5…). DXR PT still (`--renderer pathtrace --pt-samples 4`) with an
  emitter set exits 0 (emitters skipped). 3-frame animation (`--anim --path-keys --fps 6
  --fx-emitter ...`) exits 0 and every frame shows the sparks.
- **Memory:** 20 s idle window with 6 emitters / 1000 particles live (sparks + orbs, blue hour,
  radius 4): private bytes 418.7 → 418.6 MB flat (spread 0.1 MB), WM_CLOSE exit 0, no leftover
  `voxel.exe` processes.
- **Scripted UI test (`target/m25-ui-test.ps1`):** Studio → Finishing → `+ Sparks`, `+ Orbs`,
  `+ Fireflies` → `Place in viewport` → viewport click at (820, 560) moves Fireflies to
  (506, 67, 897) (toast "Placed Fireflies at (506, 67, 897)", row label updates) → F9 still
  saved with emitters → WM_CLOSE exit 0. Captured `captures\m25-ui-fx-emitters.png`.
- **CLI/persistence smoke:** with a temp `LOCALAPPDATA`, `--fx-emitter` saved 2 emitters to
  settings.json; next run logged `fx emitters: 2 from settings`; `--no-fx-emitters` skipped
  them; `--fx-emitter ... --no-fx-emitters` applied only the CLI one; bad specs exit 2.

### Captures (`captures\`)

- `m25-fx-embers.png` — blue hour, fly close-up of the garden compound: Campfire sparks +
  Ember burst rising as warm streaks with white-hot heads, bloom halo, occluded behind the
  snow pad/arch by the depth test.
- `m25-fx-fireflies.png` — starry night, fly close-up: Fireflies (54 particles, size 0.13,
  radius 5) drifting over the garden as glowing yellow-green points with star-filter glints.
- `m25-fx-orbs.png` — pastel_dream (default DOF + tilt-shift), mid-distance fly view: Floating
  orbs (36, size 0.38) blurred into soft golden bokeh discs around the pastel build.
- `m25-fx-magic.png` — blue hour, fly close-up: Fairy dust (pink orbs) + Magic sparkle (cool
  sparkles) over the garden with bloom + star filter.
- `m25-fx-welding.png` — blue hour, fly close-up: Welding spray (140 fast white-hot streaks)
  fanning out with bright star-filter rays.
- `m25-fx-sheet.png` — 2×2 contact sheet of embers / fireflies / orbs / magic (1280×780,
  640×360 tiles + labels).
- `m25-ui-fx-emitters.png` — live Studio → Finishing → FX emitters: 3 emitters listed (Ember
  burst, Floating orbs, Fireflies placed at 506,67,897), selected-emitter editor, emitters live
  in the viewport.

### Known gaps

- Raster only: DXR path-traced stills ignore the pending emitter list (no particle geometry or
  emissive contribution in PT).
- No collision/depth write (sparks fall through blocks), no local-light list contribution from
  high-power particles (P2), no lighting/fog on particles, no directional cone / box / line
  emitter shapes or viewport gizmos (placement is click-to-place on a block), no drag control
  (fixed spark drag 0.5), no per-emitter streak slider (preset-driven), streaks are elongated
  camera-facing quads rather than motion-blur trails.
- Up to 8 emitter rows are visible in Studio (16 max; beyond 8 needs deletes to edit).
- Emitters persist in `settings.json` (not per-scene `.voxel` shots); recipes and looks do not
  touch the emitter list; over a Transparent backdrop additive particles keep coverage alpha 0.


## Branding editor, overlay image, lens dirt & finishing stack (M26, 2026-12-24)

**State + persistence.** `QuickState` carries `credits_text` (default `credits`), `mark_text`
(default `logo`), `logo` (`LogoImage` w/h/rgba, path `logo_path`, cached `logo_info`), `logo_scale`
(1.0), `logo_opacity` (1.0), `credits_scale` (1.0), `credits_opacity` (1.0), `lens_dirt` (0),
`overlay` (`OverlayImage`), `overlay_image` (path), `overlay_name`, `overlay_info`,
`overlay_opacity` (1.0), `overlay_blend` (0), `overlay_fit` (0), `overlay_on` (true),
`overlay_dirty` (GPU upload pending), `logo_pick_requested` / `overlay_pick_requested`,
`text_focus` (inline text field id) and `lut_sel_name`. `AppSettings` gains `credits_text`,
`mark_text`, `logo_path`, `logo_scale`, `logo_opacity`, `credits_scale`, `credits_opacity`,
`lens_dirt`, `overlay_image`, `overlay_opacity`, `overlay_blend`, `overlay_fit`; settings
normalization trims paths, clamps every range, normalizes blend/fit ids (`overlay_blend_id` /
`overlay_fit_id`) and truncates text to the 96-byte field budget. Startup precedence is CLI
flag > loaded settings > defaults; `--logo` / `--credits` / `--mark` populate the state fields,
the saved `logo_path` / `overlay_image` reload at startup when they exist (stale saved paths are
ignored, an unreadable explicit `--logo` / `--overlay-image` exits 2). Logo state helpers:
`set_logo_image`, `clear_logo`, `set_overlay_image_state`, `clear_overlay_state`,
`refresh_brand_cache`.

**Native text input.** `vx_win32.c` adds a `WM_CHAR` arm -> `VX_EV_CHAR = 10` (`a` = UTF-32 code
point; control codes < 0x20 / 0x7F are dropped, Backspace / Enter / Tab keep arriving as key
events; UTF-16 surrogate pairs are combined through `VxApp.char_pending`). `gpu.Event.Char { cp }`
in `App.poll`; `QuickState.on_event` routes `Event.Char` to the focused field (`TEXT_FIELD_CREDITS`
/ `TEXT_FIELD_MARK`), appends via `text_append_cp` (UTF-8 encoder in `app/overlay.blood`, capped
at 96 bytes, rejects controls / surrogates / > 0x10FFFF), handles Backspace with
`text_drop_last_cp`, blurs on Enter / Esc / focus loss / any left click (`studio_on_mouse_down`
re-focuses when the click lands on a `RK_TEXT` field row), and suppresses every global shortcut
(K / L / `[` / `]` / H / Tab / C ...) while `text_focus != 0`. Drawing: 46 px row with a small
label, 25 px field box (surface2, hover, selected + accent border + 2 px accent bar when
focused), cached truncated text (`credits_disp` / `mark_disp`, rebuilt only on edits — no
per-frame string builds), `type text...` hint when empty/unfocused, 1.5 px caret right after
the text when focused.

**Native file picker.** `vx_open_file_dialog(handle, title_utf8, filter_utf8, out_utf8, out_cap)`
(also `vx_gpu.h` / `abi.blood`): `IFileOpenDialog` with `FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM |
FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR`, owner = app hwnd, STA COM handling like the folder picker,
`COMDLG_FILTERSPEC` groups built from the UTF-8 `filter_utf8` (`"*.png;*.jpg;*.jpeg;*.webp;*.bmp"`
-> `Images` + `All files (*.*)`; newline-separated `Label|patterns` groups also accepted, up to
7 + fallback). Env hook `VOXEL_TEST_FILE_PICK=<path>` returns that path immediately (no dialog).
Blood: `App.open_file_dialog(title, filter) -> Option<str>`. The app loop drains
`logo_pick_requested` (`load_logo` -> `set_logo_image`, toast `Logo loaded` / `Logo failed`,
error line) and `overlay_pick_requested` (`load_overlay_image` -> `set_overlay_image_state`, toast
`Overlay image loaded` / `Image failed`) between frames.

**Overlay image layer.** Decoded via `pkg/image` (`load_overlay_image`, straight RGBA8, Lanczos
downscale to longest edge <= 2048 px in `OverlayImage`), uploaded to the GPU between frames with
`App.set_overlay_image(q.overlay.rgba.view_of(), w, h)` -> `vx_set_overlay_image` (R8G8B8A8_UNORM
texture, SRV slot 78, post composite `t6`; raw sRGB bytes), cleared with
`App.clear_overlay_image()` -> 1x1 transparent dummy. The app loop re-syncs on `q.overlay_dirty`
(load, clear, settings reload) and the texture persists across live frames, F9 / Render still /
CLI `--render`, DXR PT stills, batch recipes and animation frames. `apply_overlay_params(params,
q)` writes the `SceneParams` tail (`overlay_opacity`, `overlay_blend`, `overlay_fit`,
`overlay_enabled = 1` only when an image is loaded and `overlay_on`, `overlay_aspect = w/h`,
`lens_dirt`) for both the live scene and every still path. Shader (`post.hlsl` composite_ps,
display-linear after lens dirt): `overlay_sample_uv` computes Fit (contain, centred, inside
test) / Fill (cover, centre crop) / Stretch UVs from screen aspect (`p1.z`) and source aspect
(`g_lens_dirt.y`), samples `t_overlay`, decodes with `srgb_to_linear`, blends Normal / Screen /
Add / Multiply / Overlay / Soft Light (`overlay_blend_mode`, W3C soft light) and lerps by
`saturate(src.a) * opacity`; coverage alpha is kept unchanged. Blend/fit enums live in
`app/overlay.blood` (0..5 / 0..2, matching `gpu.OVERLAY_BLEND_*` / `gpu.OVERLAY_FIT_*`). Studio
Finishing -> `Overlay image`: info (`loaded WxH` / `none`), `Load image...` / `Clear`, Opacity
slider, Blend cycle, Fit cycle.

**Lens dirt.** `SceneParams.lens_dirt` (0..1.2, default 0 everywhere; rigs unchanged), Studio
Finishing -> `Lens dirt` slider + stack row + settings + `--lens-dirt N`. In `composite_ps`
(display space after grain, before the overlay image, skipped when <= 0.0005): `lens_dirt_at`
builds a mask from 3-octave fbm smudges, a 10x10 jittered grid of soft dust specks (3x3 cell
search), a sparse 27x27 fine-dust grid and two thin slightly-wavy scratches (near-vertical +
diagonal); `bright = smoothstep(0.55, 1.0, luma(c))`; `c += mask * bright * (1.0, 0.94, 0.84) *
(dirt * 0.62)`.

**Finishing stack overview.** Studio -> Finishing top section `Finishing stack` (row kind
`RK_STACK`, ids `STACK_FILTER..STACK_PARTICLES`, `STACK_COUNT` 9): read-only summary rows for
Camera filter, Effect card, LUT, Split toning / detail, Lens dirt, Overlay image, FX layer, FX
emitters and Particles in the fixed pipeline order (the pipeline is not drag-reorderable; each
layer's visibility/strength is controlled by its own section or the row toggle). Togglable rows
(`stack_layer_action == 1`): Effect card off (`style_kind = 0`, clears custom selection), LUT
off (`lut_idx = 0` + `lut_refresh`), Lens dirt off (`0`), Overlay image on/off (`overlay_on`;
keeps the loaded texture), FX layer off (`0`); FX emitters row shows `Clear` (`fx_clear`).
Values use static titles / cached fields / `fmt_cached` slots 83 `lens_dirt`, 84 emitters count.
`STUDIO_MAX_ROWS` raised to 160 to fit the new rows.

**Stills / guide.** `still_layout(w, h, template, logo_aspect)` is unchanged and delegates to
`still_layout_brand(..., credits_scale, logo_scale)`: credits font size x credits_scale, mark
font size x logo_scale, logo box scaled around its bottom-right anchor and clamped inside the
frame at the same anchor (aspect preserved); scales clamp to the slider ranges. Default scales
reproduce the old layout exactly. `build_still_overlay` takes the four branding values: image
quads alpha = `255 * logo_opacity`, credits / mark text colours and their soft drop-shadow
alphas are scaled (`still_alpha_mul`), text colours stay `rgba(255,255,255,242)`. Placeholder
rule (`still_show_credits` / `still_show_mark`): Gallery always draws credits / mark (empty
text -> `credits` / `logo` placeholders); Clean/Cinema draw a layer only when the text is set
and differs from the placeholder. `render_still_encoded` takes `credits_scale`, `credits_opacity`,
`logo_scale`, `logo_opacity`; `render_current_still` and `anim_render_next` read
`q.credits_text`, `q.mark_text`, `q.logo`, the four branding values and `apply_overlay_params`
directly from state (raw `credits_arg` / `mark_arg` / `has_logo` / `logo` threading removed
except at startup). Quick-mode `draw_frame_guide` shows the real (truncated, cached) credits and
mark text with opacity applied and dims the `logo` placeholder when a logo is loaded (no image
draw in the live guide; stills draw the image).

**Captures (`captures\`).**
- `m26-branded-still.png` - 1024x1024 Gallery card, Golden Hour, custom credits
  `WINTER WONDERLAND | CHRISTMAS ISLAND` (credits size 1.15x, opacity 0.9), logo
  `design\icon\voxel-icon-256.png` at size 1.6x / opacity 0.85, border inset and shadow.
- `m26-ui-overlay.png` - live Studio -> Overlay tab: Credits field focused with caret and the
  custom title, Mark `WINTER 2026`, `Load logo...` / `Clear logo`, `Logo loaded 256x256`, Logo
  size 1.70x, Logo opacity 0.41, Credits size 1.12x, Credits opacity 0.82, Placeholders row.
- `m26-overlay-image.png` - Golden Hour 1280x720 Clean still with
  `--overlay-image app\overlays\sample_vignette.png,0.9,overlay,fit` (16:9 sample overlay:
  soft dark vignette + warm top-right light leak + rose bottom-left leak; Overlay blend 0.9).
- `m26-lens-dirt.png` - sun-facing Golden Hour view (`--azimuth 135 --elev 24`, 1280x720) with
  `--lens-dirt 0.9`: subtle smudges / dust specks / scratches glinting in the bright sky/snow.
- `m26-ui-finishing-stack.png` - live Studio -> Finishing top `Finishing stack` with Effect card
  Cel / Toon On, LUT teal_orange.cube On, Lens dirt 0.90 On, Overlay image
  sample_vignette.png On (loaded via the picker, opacity 0.80, Blend Screen, Fit Fit), FX layer
  Flare On, FX emitters 1 emitters, Particles Dust; below it the Effect card / LUT / FX emitters
  sections.
- `m26-out/` - intermediate scripted-test screenshots and the F9 stills from both sessions.
- `app/overlays/sample_vignette.png` - committed 1024x576 sample overlay image generated with
  `System.Drawing` (transparent centre, dark corner vignette, warm top-right leak, rose
  bottom-left leak).

**Verification (CardyCraft "Christmas Island" 1.20.1, radius 4, RTX 3060 Laptop).**
- `blood check` ok, `blood lint gpu app` 0 findings, `blood test` **241 tests green** (5 new
  tests: overlay enums/parsers/clamps/`--overlay-image`, text editing UTF-8, branding still
  layout + alpha scaling + placeholder visibility, settings round-trip/normalize, Studio
  Overlay/Finishing rows + stack toggles + `apply_overlay_params`), build ok.
- Default-state stills unchanged: 1280x720 Clean Golden Hour `--clock 2.0` renders
  SHA-256 `F9FE099EDDC58BB6B75ADF774A1B3BB76547F530F81A9BBB229F13C38BFB6925` both at defaults
  and with explicit `--credits credits --mark logo` (and with `--overlay-opacity 0.9 --lens-dirt 0`
  and no image); 1024x1024 Gallery default == explicit placeholders
  (`10E1AD70642B2159...`). All new composite branches are skipped at their defaults.
- `--frames 60 --headless` exit 0 (215 fps at 640x360); `--batch` 7 files in 652 ms with overlay
  image + lens dirt + credits; 2-frame `--anim` with overlay + lens dirt + branding exit 0
  (frames saved); DXR PT still (`--renderer pathtrace --pt-samples 8`) with overlay image +
  lens dirt exit 0; JPG with overlay exit 0.
- Transparent PNG + overlay image (640x360, overlay blend 0.80): with `--fxaa off` the alpha
  channel is bit-identical with/without the overlay (0 mismatches) while 152,785 opaque pixels
  change RGB; with FXAA on alpha stays 0 for sky / 255 for world and only 54 of 57,600 sampled
  partial-coverage edge pixels differ by FXAA's luma-driven blending.
- D3D12 debug layer (`VX_D3D12_DEBUG=1 VX_LOG=1`): live 20 frames Studio with overlay + lens
  dirt: 0 errors (20 pre-existing ClearRenderTargetView warnings); raster still with logo +
  overlay + lens dirt: 0 errors / 4 warnings; PT still: 0 errors / 4 warnings; transparent
  still: 0 errors / 4 warnings.
- Memory: 20 s idle Studio Finishing with overlay image + lens dirt live: private bytes flat
  **425.7 MB** (spread 0.0 MB), WM_CLOSE exit 0, no leftover `voxel.exe`.
- Lens dirt A/B (0.9 vs 0, sun-facing 1280x720): mean abs RGB sum 0.5/765, 1.9 % of pixels moved
  by > 6 (sum), bright-area mean 0.59 vs dark-area 0.00 (glints only in highlights).
- Settings persistence: first run with all branding/overlay/lens-dirt flags saved
  `settings.json` (`credits_text`, `mark_text`, `logo_path`, `logo_scale 1.4`, `logo_opacity 0.8`,
  `credits_scale 1.2`, `credits_opacity 0.9`, `lens_dirt 0.65`, `overlay_image`,
  `overlay_opacity 0.55`, `overlay_blend "screen"`, `overlay_fit "fill"`); second run without
  those flags logged `logo: 256x256 from design\icon\voxel-icon-256.png` +
  `overlay image: 1024x576 from app\overlays\sample_vignette.png` and rendered a byte-identical
  still (same SHA-256).
- Scripted UI test (`target/m26-ui-test.ps1`, PostMessage): session 1 - Studio -> Overlay ->
  click Credits field -> 7 Backspaces clear `credits` -> WM_CHAR types
  `WINTER WONDERLAND | CHRISTMAS ISLAND` -> click Mark -> clear + type `WINTER 2026` -> Tab
  presses do not cycle the camera / hide the UI -> `Load logo...` via `VOXEL_TEST_FILE_PICK`
  loads the 256x256 icon -> Logo size 1.70x / Logo opacity 0.41 / Credits size 1.12x /
  Credits opacity 0.82 via track clicks -> focus Credits -> capture -> F9 still (1024x1024
  gallery, saved to `captures\m26-out\session1`) shows the new title, logo size and opacity ->
  WM_CLOSE exit 0. Session 2 - Studio -> Finishing -> wheel to the bottom -> Lens dirt slider
  0.90 -> `Load image...` via `VOXEL_TEST_FILE_PICK` loads `sample_vignette.png` (1024x576) ->
  Opacity 0.80 -> Blend Normal -> Screen -> wheel to top -> capture shows the stack with
  `Overlay image sample_vignette.png On`, `Lens dirt 0.90 On`, `Effect card Cel / Toon On`,
  `LUT teal_orange.cube On`, `FX layer Flare On`, `FX emitters 1 emitters` -> F9 still saved
  -> WM_CLOSE exit 0. Both sessions alive through the test, no leftover `voxel.exe` processes.

**Known gaps (M26).** Single screen-space overlay image layer with fixed fit modes (no free
position / rotation / scale / tint / shadow transform, no world-plane placement or gizmos, no
multi-layer overlay/watermark stack with per-layer z-order/anchors/drag-reorder); the Finishing
stack overview is fixed pipeline order with On/Off toggles only (no drag-reorder, duplicate,
delete or per-layer strength edit from the list; no layer masks); text fields are append/backspace
only (no selection, clipboard, caret movement or cursor keys); lens dirt is one procedural layer
with no per-rig defaults or user mask; placeholder text `credits` / `logo` typed explicitly in
Clean/Cinema is treated as the placeholder (hidden) - use any other text.

## Named shots list (M27, 2026-12-24)

A named shot is a complete, reproducible snapshot of a still: camera + look + finishing stack +
branding + output frame, persisted as readable JSON. Shots are global (not per world/save) and
stored in `%LOCALAPPDATA%\Voxel\shots.json`; env `VOXEL_SHOTS_PATH` overrides the file path
(scripted tests use a temp file, `--no-settings` does not disable shots). Pure model/list/state
helpers live in `app/shotlist.blood` (`app/shots.blood` remains the Find-a-shot auto scout and
`--shot N` keeps its meaning). Missing fields default gracefully, unknown keys are ignored,
corrupt/wrong-typed JSON loads as an empty list without touching the file until the next save,
and every field is clamped/normalized on decode.

**`shots.json` format** - `{ "version": 1, "shots": [ NamedShot, ... ] }` (compact `std.json`;
strings escaped, UTF-8). Names are trimmed and capped at 48 UTF-8 bytes; lookup/upsert is
case-insensitive, saving an existing name replaces it in place and keeps its position, new names
append, max 64 shots. Empty names are rejected. Per-shot fields (all defaulted):

- `name`, `world` (informational + CLI world restore), `has_region`, `region_cx`, `region_cz`,
  `world_pivot_x/y/z` (loaded region chunk + shadow/light/mist anchor).
- Camera: `camera_mode` (`orbit`/`fly`/`iso`), `pivot_x/y/z`, `pivot_base_y`, `azimuth`,
  `elevation_deg`, `distance`, `fly_x/y/z`, `fly_yaw`, `fly_pitch`, `fly_speed`, `iso_size`,
  `fov_deg`; camera path `path_keys` (`ShotKey`: `time_s`, `ex/ey/ez`, `tx/ty/tz`, `fov_deg`),
  `path_duration_s`, `path_easing`, `path_preview`, `path_playhead_s` (playback is paused on load).
- Look/finishing: `look`, `time_mode_custom`, `time_hours`, `preset_time_hours`, `tweaks`
  (`LookTweaks`: every live Studio override incl. DOF focus/aperture/max blur, tilt-shift,
  particle kind/amount, cloud cover/altitude/thickness, mist, water, god rays, flares/leaks/star
  filter, exposure/bloom/saturation/contrast/warmth/vignette/grain), `filter`, `fx_layer`.
- Effect card: `style_kind`, `style_amount`, `style_param`..`style_param4`, `style_outline`,
  `style_r/g/b`, `style_custom` (custom `.vxshader` card stem/name, takes precedence over
  `style_kind` when the card is loaded; missing -> built-in fallback).
- LUT + grade tail: `lut` (selected `.cube` path; resolved against the LUT folder at apply, a
  stored path that exists is added to the cycle), `lut_strength`, `split_shadow`,
  `split_highlight`, `split_strength`, `split_balance`, `sharpen`, `clarity`.
- Branding/display: `credits_text`, `mark_text`, `logo_path`, `logo_scale`, `logo_opacity`,
  `credits_scale`, `credits_opacity`, `lens_dirt`, `overlay_image`, `overlay_opacity`,
  `overlay_blend` (`normal|screen|add|multiply|overlay|softlight`), `overlay_fit`
  (`fit|fill|stretch`), `overlay_on`. Logo/overlay images reload from disk on load (missing file
  clears that layer; missing custom card/LUT falls back).
- Output frame: `aspect` (`16:9|1:1|4:5|3:2|9:16|2.39:1`), `template` (`""` = follow aspect,
  else `clean|gallery|cinema`), `still_w`, `still_h` (0/0 = aspect default), `format`
  (`png|jpg|webp`), `quality` (1..100), `transparent`, `samples` (1..32), `renderer`
  (`raster|pathtrace`), `pt_samples` (1..512), `pt_bounces` (1..4), `pt_denoise`.
- Diorama clip: `clip_enabled`, `clip_shape` (`cylinder|box`), `clip_radius`, `clip_half_w`,
  `clip_half_d`, `clip_bottom_off`, `clip_top_off`, `clip_center_on_pivot`, `clip_cx`, `clip_cz`
  (re-applies by remeshing the loaded region when the clip differs).
- FX emitters: `fx_emitters` (`Vec<FxEmitterSave>`: kind, preset, position, radius, count, size,
  speed, gravity, lifetime, wander, twinkle, streak, colour, intensity, colour preset).
- Not captured (global/session state): material override rules (`materials.json`), theme,
  Studio mode, output-folder preference, camera-path `anim_fps`, terrain/world data.

**Studio → Render → Shots** (first section of the Render tab, `SEC_REN_SHOTS`): inline `Shot name`
text field (`RK_TEXT` / `TEXT_FIELD_SHOT_NAME`, same focus/typing/Backspace mechanism as M26
branding fields; shortcuts suppressed while focused; Enter saves, Esc blurs; starts as `Shot 1`),
`Save shot` button (upserts current state under the typed name; status toast `Saved shot 'NAME'`),
`saved shots` count (`n / 64`), empty-state row `No saved shots yet — type a name and Save shot`,
then one row per shot (`RK_SHOTROW`, up to 16 visible; selected row highlighted; name + prebuilt
summary `look · aspect · template · style|filter · W×H`; click selects and copies the name into
the field) with `Load` / `Update` / `Delete` / `Render` buttons, `Render all` button and a
`Last shot` status row. Load applies the full shot to the live session (camera snaps to the
saved pose, look/time/tweaks/filter/card/LUT/grade/branding/overlay/lens dirt/emitters/output
frame/clip update, logo/overlay upload and LUT sync run between frames, world re-lights and
resamples; status `Loaded shot 'NAME'`). Update overwrites the shot with the current state keeping
its name; Delete removes it; Render renders one shot into the effective output folder as
`<safe-name>.<ext>` with the shot's own frame/style without permanently changing the session
(state is snapshotted and restored); Render all queues every saved shot the same way (one per
frame, clip remeshed per shot) and toasts `Rendered N shots to <dir>`. Studio edits persist to
`shots.json` between frames when `shots_dirty` is set.

**CLI** - `--save-shot NAME` captures the state configured by all other startup flags (world/demo
flags, preset/filter/style/LUT/split/sharpen/clarity/aspect/template/size/format/branding/overlay/
lens dirt/fx-emitter/clip/camera/center/shot/time/clock) and prints
`saved shot 'NAME' (N in <path>)`; without a render/run target it exits 0 right after saving.
`--use-shot NAME` loads a shot at startup: startup order is defaults → settings → `--use-shot` →
explicit CLI flags (CLI flags tweak the loaded shot; a loaded shot becomes the settings layer via
`shot_to_settings` and its extras — camera pose/mode, clip center, tweaks/time, effect-card
params, camera path, custom card — apply before the explicit CLI override blocks). With no
`--world`/`--demo`/`--home` the shot's stored world folder is loaded when it exists. The shot's
stored region chunk is loaded first when no explicit center/fly flags are given, then the exact
pivot/camera/world anchor are restored. `--render-shot NAME DIR` renders one shot headlessly to
`DIR/<safe-name>.<ext>` (world = `--world` or stored world folder; output format/size/aspect/
template/branding from the shot; explicit `--samples`/`--renderer`/`--pt-*`/`--clock` override);
`--render-all-shots DIR` queues all saved shots (one `shot: i/N 'NAME' -> path (WxH, N ms)` line
each, `shots done: N files in N ms`, exit 5 if any failed; empty list prints a note and exits 0;
world = `--world` or the first stored world folder); `--list-shots` prints names + summaries and
exits 0. Unknown shot names exit 2 with the available names; `--render-shot`/`--render-all-shots`
cannot combine with `--render`/`--batch`/`--anim`/`--video` or `--use-shot`; `--shot N` is
untouched. `--help` documents all flags.

**Verification (2026-12-24).** Blood 0.0.22: `blood check gpu app` ok, `blood lint gpu app` 0
findings, `blood test` **245 green** (4 new tests: full-field round-trip + JSON escaping, corrupt/
partial/bogus-field decode, list ops/name truncation/cap/Studio helpers, `shot_to_settings` +
Render tab Shots row layout), build ok (`target\voxel.exe`).
- CLI round-trip (`target/m27-cli-test.ps1`): default path resolution (`%LOCALAPPDATA%\Voxel\
  shots.json` without env override), empty list `--list-shots` exit 0, `--render-all-shots` empty
  exit 0, 4 diverse `--save-shot` shots (Golden Wide / Noir Square / LUT Cinema / Pixel Diorama;
  different looks, camera angles, aspects, templates, logo/overlay/credits/mark, cel/pixelate
  cards, LUT, lens dirt, FX emitters), `--list-shots` prints names + summaries, unknown name
  exit 2, `--render-shot "Noir Square" DIR` without `--world` (stored world, 512x512), explicit
  `--preset`/`--size` override (320x180), `--render-all-shots DIR` 4 files with expected dims
  (and 5 shots in the UI list: 640x360 / 512x512 / 800x336 / 640x640 / 960x540),
  `--use-shot "Noir Square" --render` SHA-256 equal to `--render-shot`
  (`D443E64F...C368CE`), `--render-all-shots` noir-square identical to render-shot, case-
  insensitive upsert keeps count/position, `--save-shot` + `--render` saves then renders,
  `--use-shot "Noir Square" --frames 60` live exit 0 (`summary: 60 frames`), `--demo mesh
  --save-shot` exit 0, deterministic default still hash `420071B2...96BF50` (two runs; identical
  to the pre-shot-feature 640x360 golden path; code paths unchanged when no shot flag is given).
- Scripted UI (`target/m27-ui-test.ps1`, PostMessage, `target/m27-ui`): preseed 3 + 1 shots via
  CLI, launch `--studio` 1280x960, click Render rail tab, Load Noir Square (look/aspect/template/
  overlay/lens dirt/emitters apply live; toast + `Last shot` update), `]` twice changes custom
  time, Update row 1 persists `time_mode_custom=true time_hours=23`, inline name field clear +
  type `Temp Delete` + Enter saves, Delete row removes it, load Golden Wide + `]` + save
  `UI Added Shot` (5 shots), focus name field capture, Render row 0 writes `golden-wide.png`,
  Render all writes 5 files (clip remesh for Pixel Diorama, 590-720 ms total), Load Golden Wide
  again, WM_CLOSE exit 0, app alive throughout, no leftover `voxel.exe`.
- Debug layer (`VX_D3D12_DEBUG=1 VX_LOG=1`): baseline still, `--use-shot` still and `--use-shot`
  live run all `0 errors`; only the pre-existing `ClearRenderTargetView` creation warning (4 for
  still runs, more warnings on a 30-frame live run as each frame clears targets).
- Memory (`target/m27-mem-test.ps1`): Studio Render tab with 5 shots loaded, Load clicked, 20 s
  idle: private bytes `424.6 → 424.6 → 423.3` then flat (`423.3` MB, min 423.3 / max 424.6,
  spread 1.3 MB; an earlier run measured 425.7 -> 424.5 MB, spread 1.2 MB) - no per-frame
  allocation from the Shots UI (fixed-size row list, cached summaries/display strings).
- Captures: `captures/m27-ui-shots.png` (Studio Render → Shots with 5 saved shots, selected row,
  focused name field, toast), `captures/m27-ui-shots-loaded.png` (after Load of Golden Wide:
  look chip/state updated, selected row + `Loaded 'Golden Wide'`), `captures/m27-shots-sheet.png`
  (2x2 contact sheet of `--render-all-shots` output: Golden Wide, Noir Square, LUT Cinema,
  Pixel Diorama).

**Known gaps (M27).** Per-shot material override sets (material rules stay global in
`materials.json`), shot thumbnails / previews in the list, encoding/output preview before render,
drag reorder, rename UI (Save with a new name creates a copy; no in-place rename button), cross-
world auto-switching for `--render-all-shots` / Studio Render all (one loaded world is used:
`--world` or the first shot's stored world; Studio Load keeps the current world), per-shot
`--clock`/animation/time-budget jobs (shots are stills only - no video/animation shots),
`anim_fps`, list paging beyond the first 16 rows (shows `Showing first 16 of N`), no selection/
clipboard/caret movement in the name field beyond M26's append/backspace editing, no
multi-select or duplicate button, and no undo.
