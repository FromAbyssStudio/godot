/**************************************************************************/
/*  goethe_editor_workspace.cpp                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             AETHERION ENGINE                           */
/*                     https://github.com/RogueFairyStudios               */
/**************************************************************************/

#include "goethe_editor_workspace.h"

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/separator.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"

// ============================================================================
// GoetheSandboxContext
// ============================================================================

void GoetheSandboxContext::_bind_methods() {
	ClassDB::bind_method(D_METHOD("goethe_has_flag", "key"), &GoetheSandboxContext::goethe_has_flag);
	ClassDB::bind_method(D_METHOD("goethe_set_flag", "key", "value"), &GoetheSandboxContext::goethe_set_flag);
	ClassDB::bind_method(D_METHOD("goethe_has_inventory_item", "id"), &GoetheSandboxContext::goethe_has_inventory_item);
	ClassDB::bind_method(D_METHOD("goethe_get_var", "key"), &GoetheSandboxContext::goethe_get_var);
	ClassDB::bind_method(D_METHOD("goethe_set_var", "key", "value"), &GoetheSandboxContext::goethe_set_var);
}

void GoetheSandboxContext::clear_all() {
	for (KeyValue<String, bool> &E : flags_) {
		E.value = false;
	}
	for (KeyValue<String, bool> &E : inventory_) {
		E.value = false;
	}
	vars_.clear();
}

void GoetheSandboxContext::set_flag_state(const String &p_key, bool p_val) {
	flags_[p_key] = p_val;
}

bool GoetheSandboxContext::get_flag_state(const String &p_key) const {
	return flags_.has(p_key) ? flags_[p_key] : false;
}

void GoetheSandboxContext::set_item_state(const String &p_key, bool p_val) {
	inventory_[p_key] = p_val;
}

bool GoetheSandboxContext::get_item_state(const String &p_key) const {
	return inventory_.has(p_key) ? inventory_[p_key] : false;
}

bool GoetheSandboxContext::goethe_has_flag(const String &p_key) const {
	return get_flag_state(p_key);
}

void GoetheSandboxContext::goethe_set_flag(const String &p_key, bool p_val) {
	flags_[p_key] = p_val;
}

bool GoetheSandboxContext::goethe_has_inventory_item(const String &p_id) const {
	return get_item_state(p_id);
}

String GoetheSandboxContext::goethe_get_var(const String &p_key) const {
	return vars_.has(p_key) ? vars_[p_key] : String();
}

void GoetheSandboxContext::goethe_set_var(const String &p_key, const String &p_val) {
	vars_[p_key] = p_val;
}

// ============================================================================
// Formatting & YAML Surgical Helpers
// ============================================================================

static Ref<StyleBoxFlat> _make_box(const Color &p_bg, const Color &p_border, int p_radius, float p_pad_h, float p_pad_v, int p_border_w = 1) {
	Ref<StyleBoxFlat> sb;
	sb.instantiate();
	sb->set_bg_color(p_bg);
	sb->set_border_color(p_border);
	sb->set_border_width_all(p_border_w);
	sb->set_corner_radius_all(p_radius);
	sb->set_content_margin_individual(p_pad_h, p_pad_v, p_pad_h, p_pad_v);
	return sb;
}

static int _leading_spaces(const String &p_line) {
	int count = 0;
	while (count < p_line.length() && p_line[count] == ' ') {
		count++;
	}
	return count;
}

static String _strip_yaml_scalar(const String &p_raw) {
	String s = p_raw.strip_edges();
	// Strip trailing comment if unquoted
	if (!s.begins_with("\"") && !s.begins_with("'")) {
		int hash_pos = s.find(" #");
		if (hash_pos >= 0) {
			s = s.substr(0, hash_pos).strip_edges();
		}
	}
	if ((s.begins_with("\"") && s.ends_with("\"") && s.length() >= 2) ||
			(s.begins_with("'") && s.ends_with("'") && s.length() >= 2)) {
		s = s.substr(1, s.length() - 2);
	}
	return s;
}

static String _escape_yaml_double_quoted(const String &p_text) {
	String out = "\"";
	for (int i = 0; i < p_text.length(); i++) {
		char32_t c = p_text[i];
		if (c == '\\') {
			out += "\\\\";
		} else if (c == '"') {
			out += "\\\"";
		} else if (c == '\n') {
			out += "\\n";
		} else if (c == '\r') {
			// skip CR
		} else if (c == '\t') {
			out += "\\t";
		} else {
			out += String::chr(c);
		}
	}
	out += "\"";
	return out;
}

static String _repeat_spaces(int p_count) {
	String s;
	for (int i = 0; i < p_count; i++) {
		s += " ";
	}
	return s;
}

static String _join_lines(const PackedStringArray &p_lines) {
	String out;
	for (int i = 0; i < p_lines.size(); i++) {
		if (i > 0) {
			out += "\n";
		}
		out += p_lines[i];
	}
	if (!out.ends_with("\n")) {
		out += "\n";
	}
	return out;
}

// ============================================================================
// GoetheEditorWorkspace
// ============================================================================

GoetheEditorWorkspace::GoetheEditorWorkspace() {
	set_name(TTRC("Goethe"));
	set_icon_name("ScriptExtend");
	set_available_layouts(EditorDock::DOCK_LAYOUT_MAIN_SCREEN | EditorDock::DOCK_LAYOUT_FLOATING);
	set_default_slot(EditorDock::DOCK_SLOT_MAIN_SCREEN);
	set_dock_shortcut(ED_SHORTCUT("editor/editor_goethe", TTRC("Open Goethe Workspace"), KeyModifierMask::CTRL | Key::F6));
	set_process_shortcut_input(true);

	project.instantiate();
	active_dialogue.instantiate();
	sim_runner.instantiate();
	sandbox_ctx = memnew(GoetheSandboxContext);
	sim_runner->set_context(sandbox_ctx);
	sim_runner->connect("node_presented", callable_mp(this, &GoetheEditorWorkspace::_on_runner_node_presented));
	sim_runner->connect("choices_offered", callable_mp(this, &GoetheEditorWorkspace::_on_runner_choices_offered));
	sim_runner->connect("effect_triggered", callable_mp(this, &GoetheEditorWorkspace::_on_runner_effect_triggered));
	sim_runner->connect("dialogue_completed", callable_mp(this, &GoetheEditorWorkspace::_on_runner_completed));
	sim_runner->connect("dialogue_aborted", callable_mp(this, &GoetheEditorWorkspace::_on_runner_aborted));

	VBoxContainer *root_vb = memnew(VBoxContainer);
	root_vb->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	root_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	root_vb->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	root_vb->add_theme_constant_override("separation", int(6 * EDSCALE));
	add_child(root_vb);

	// ------------------------------------------------------------------------
	// 1. Top Workspace Toolbar
	// ------------------------------------------------------------------------
	top_bar_panel = memnew(PanelContainer);
	top_bar_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	root_vb->add_child(top_bar_panel);

	HBoxContainer *top_hb = memnew(HBoxContainer);
	top_hb->add_theme_constant_override("separation", int(8 * EDSCALE));
	top_bar_panel->add_child(top_hb);

	VBoxContainer *file_info_vb = memnew(VBoxContainer);
	file_info_vb->add_theme_constant_override("separation", 0);
	file_info_vb->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	top_hb->add_child(file_info_vb);

	project_badge_label = memnew(Label(TTR("Goethe Dialogue Studio")));
	file_info_vb->add_child(project_badge_label);

	active_file_label = memnew(Label(TTR("No dialogue loaded")));
	file_info_vb->add_child(active_file_label);

	top_hb->add_child(memnew(VSeparator));

	open_gproj_button = memnew(Button(TTR("Project (.gproj)...")));
	open_gproj_button->set_tooltip_text(TTR("Open a Goethe Narrative Project manifest (.gproj.yaml) with cast, portraits, and scenes."));
	open_gproj_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_open_gproj_pressed));
	top_hb->add_child(open_gproj_button);

	new_scene_button = memnew(Button(TTR("New Scene...")));
	new_scene_button->set_tooltip_text(TTR("Create a new Goethe dialogue YAML file."));
	new_scene_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_new_scene_pressed));
	top_hb->add_child(new_scene_button);

	open_yaml_button = memnew(Button(TTR("Open YAML...")));
	open_yaml_button->set_tooltip_text(TTR("Open an existing Goethe dialogue YAML file."));
	open_yaml_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_open_yaml_pressed));
	top_hb->add_child(open_yaml_button);

	save_button = memnew(Button(TTR("Save")));
	save_button->set_tooltip_text(TTR("Save active Goethe YAML file (Ctrl+S)."));
	save_button->set_disabled(true);
	save_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_save_pressed));
	top_hb->add_child(save_button);

	reload_button = memnew(Button);
	reload_button->set_tooltip_text(TTR("Reload active file from disk & rescan workspace"));
	reload_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_reload_pressed));
	top_hb->add_child(reload_button);

	Control *spacer_l = memnew(Control);
	spacer_l->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	top_hb->add_child(spacer_l);

	// Center View Mode Switcher
	Ref<ButtonGroup> view_group;
	view_group.instantiate();

	HBoxContainer *mode_hb = memnew(HBoxContainer);
	mode_hb->add_theme_constant_override("separation", int(2 * EDSCALE));
	top_hb->add_child(mode_hb);

	mode_graph_btn = memnew(Button(TTR("Graph")));
	mode_graph_btn->set_toggle_mode(true);
	mode_graph_btn->set_pressed(true);
	mode_graph_btn->set_button_group(view_group);
	mode_graph_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_view_mode_selected).bind(VIEW_GRAPH_ONLY));
	mode_hb->add_child(mode_graph_btn);

	mode_split_btn = memnew(Button(TTR("Split")));
	mode_split_btn->set_toggle_mode(true);
	mode_split_btn->set_button_group(view_group);
	mode_split_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_view_mode_selected).bind(VIEW_SPLIT));
	mode_hb->add_child(mode_split_btn);

	mode_yaml_btn = memnew(Button(TTR("YAML")));
	mode_yaml_btn->set_toggle_mode(true);
	mode_yaml_btn->set_button_group(view_group);
	mode_yaml_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_view_mode_selected).bind(VIEW_YAML_ONLY));
	mode_hb->add_child(mode_yaml_btn);

	Control *spacer_r = memnew(Control);
	spacer_r->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	top_hb->add_child(spacer_r);

	validation_pill = memnew(PanelContainer);
	validation_pill->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	top_hb->add_child(validation_pill);

	validation_label = memnew(Label(TTR("Ready")));
	validation_pill->add_child(validation_label);

	auto_layout_button = memnew(Button(TTR("Auto-Layout")));
	auto_layout_button->set_tooltip_text(TTR("Arrange dialogue nodes left-to-right from startNode."));
	auto_layout_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_auto_layout_pressed));
	top_hb->add_child(auto_layout_button);

	add_node_button = memnew(Button(TTR("Add Node")));
	add_node_button->set_tooltip_text(TTR("Add a new dialogue node to the current scene."));
	add_node_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_add_node_pressed));
	top_hb->add_child(add_node_button);

	simulate_button = memnew(Button(TTR("Playtest")));
	simulate_button->set_tooltip_text(TTR("Start live interactive dialogue simulation with portraits, choices, and flags."));
	simulate_button->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_simulate_toolbar_pressed));
	top_hb->add_child(simulate_button);

	// Validation / parse error banner
	error_banner = memnew(PanelContainer);
	error_banner->set_visible(false);
	root_vb->add_child(error_banner);

	error_banner_label = memnew(Label);
	error_banner_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	error_banner->add_child(error_banner_label);

	// ------------------------------------------------------------------------
	// 2. Main 3-Pane Workspace Split
	// ------------------------------------------------------------------------
	HSplitContainer *outer_split = memnew(HSplitContainer);
	outer_split->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	outer_split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	outer_split->set_split_offset(int(265 * EDSCALE));
	root_vb->add_child(outer_split);

	// --- Left Pane: Scenes & Cast Explorer ---
	left_tabs = memnew(TabContainer);
	left_tabs->set_custom_minimum_size(Size2(220 * EDSCALE, 0));
	outer_split->add_child(left_tabs);

	// Tab 0: Scenes
	VBoxContainer *scenes_vb = memnew(VBoxContainer);
	scenes_vb->set_name(TTRC("Scenes"));
	scenes_vb->add_theme_constant_override("separation", int(6 * EDSCALE));
	left_tabs->add_child(scenes_vb);

	scene_filter_edit = memnew(LineEdit);
	scene_filter_edit->set_placeholder(TTR("Filter scenes & dialogues..."));
	scene_filter_edit->set_clear_button_enabled(true);
	scene_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &GoetheEditorWorkspace::_on_scene_filter_changed));
	scenes_vb->add_child(scene_filter_edit);

	scenes_list = memnew(ItemList);
	scenes_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	scenes_list->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scenes_list->set_allow_reselect(true);
	scenes_list->connect("item_selected", callable_mp(this, &GoetheEditorWorkspace::_on_scene_selected));
	scenes_vb->add_child(scenes_list);

	// Tab 1: Cast
	VBoxContainer *cast_vb = memnew(VBoxContainer);
	cast_vb->set_name(TTRC("Cast"));
	cast_vb->add_theme_constant_override("separation", int(6 * EDSCALE));
	left_tabs->add_child(cast_vb);

	cast_filter_edit = memnew(LineEdit);
	cast_filter_edit->set_placeholder(TTR("Filter cast & speakers..."));
	cast_filter_edit->set_clear_button_enabled(true);
	cast_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &GoetheEditorWorkspace::_on_cast_filter_changed));
	cast_vb->add_child(cast_filter_edit);

	ScrollContainer *cast_scroll = memnew(ScrollContainer);
	cast_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	cast_scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	cast_scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	cast_vb->add_child(cast_scroll);

	cast_cards_vb = memnew(VBoxContainer);
	cast_cards_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	cast_cards_vb->add_theme_constant_override("separation", int(6 * EDSCALE));
	cast_scroll->add_child(cast_cards_vb);

	// --- Center + Right Split ---
	HSplitContainer *inner_split = memnew(HSplitContainer);
	inner_split->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	inner_split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	inner_split->set_split_offset(int(780 * EDSCALE));
	outer_split->add_child(inner_split);

	// --- Center Workspace (GraphEdit + YAML CodeEdit) ---
	center_split = memnew(HSplitContainer);
	center_split->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	center_split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	center_split->set_split_offset(int(430 * EDSCALE));
	inner_split->add_child(center_split);

	graph_panel = memnew(PanelContainer);
	graph_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	graph_panel->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	graph_panel->set_custom_minimum_size(Size2(260 * EDSCALE, 0));
	center_split->add_child(graph_panel);

	graph_edit = memnew(GraphEdit);
	graph_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	graph_edit->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	graph_edit->set_right_disconnects(true);
	graph_edit->add_valid_connection_type(0, 0);
	graph_edit->set_minimap_enabled(true);
	graph_edit->set_minimap_size(Vector2(160, 110) * EDSCALE);
	graph_edit->connect("node_selected", callable_mp(this, &GoetheEditorWorkspace::_on_graph_node_selected));
	graph_edit->connect("connection_request", callable_mp(this, &GoetheEditorWorkspace::_on_graph_connection_request));
	graph_edit->connect("disconnection_request", callable_mp(this, &GoetheEditorWorkspace::_on_graph_disconnection_request));
	graph_panel->add_child(graph_edit);

	yaml_panel = memnew(PanelContainer);
	yaml_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	yaml_panel->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	yaml_panel->set_custom_minimum_size(Size2(260 * EDSCALE, 0));
	yaml_panel->set_visible(false);
	center_split->add_child(yaml_panel);

	VBoxContainer *yaml_vb = memnew(VBoxContainer);
	yaml_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	yaml_vb->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	yaml_vb->add_theme_constant_override("separation", int(4 * EDSCALE));
	yaml_panel->add_child(yaml_vb);

	yaml_header_label = memnew(Label(TTR("YAML Source")));
	yaml_header_label->set_theme_type_variation("HeaderSmall");
	yaml_vb->add_child(yaml_header_label);

	yaml_editor = memnew(CodeEdit);
	yaml_editor->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	yaml_editor->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	yaml_editor->set_draw_line_numbers(true);
	yaml_editor->set_draw_fold_gutter(true);
	yaml_editor->set_line_folding_enabled(true);
	yaml_editor->set_indent_using_spaces(true);
	yaml_editor->set_indent_size(2);
	yaml_editor->set_auto_indent_enabled(true);
	yaml_editor->add_comment_delimiter("#", "", true);
	yaml_editor->add_string_delimiter("\"", "\"", false);
	yaml_editor->add_string_delimiter("'", "'", false);
	yaml_editor->connect(SceneStringName(text_changed), callable_mp(this, &GoetheEditorWorkspace::_on_yaml_text_changed));
	yaml_vb->add_child(yaml_editor);

	yaml_debounce_timer = memnew(Timer);
	yaml_debounce_timer->set_wait_time(0.32);
	yaml_debounce_timer->set_one_shot(true);
	yaml_debounce_timer->connect("timeout", callable_mp(this, &GoetheEditorWorkspace::_on_yaml_debounce_timeout));
	add_child(yaml_debounce_timer);

	// --- Right Dock: Node Inspector & Live Simulator ---
	right_tabs = memnew(TabContainer);
	right_tabs->set_custom_minimum_size(Size2(310 * EDSCALE, 0));
	inner_split->add_child(right_tabs);

	// Right Tab 0: Node Inspector
	ScrollContainer *insp_scroll = memnew(ScrollContainer);
	insp_scroll->set_name(TTRC("Inspector"));
	insp_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	insp_scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	insp_scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	right_tabs->add_child(insp_scroll);

	MarginContainer *insp_margin = memnew(MarginContainer);
	insp_margin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	insp_margin->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	insp_margin->add_theme_constant_override("margin_left", int(10 * EDSCALE));
	insp_margin->add_theme_constant_override("margin_top", int(10 * EDSCALE));
	insp_margin->add_theme_constant_override("margin_right", int(10 * EDSCALE));
	insp_margin->add_theme_constant_override("margin_bottom", int(10 * EDSCALE));
	insp_scroll->add_child(insp_margin);

	VBoxContainer *insp_outer_vb = memnew(VBoxContainer);
	insp_outer_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	insp_outer_vb->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	insp_margin->add_child(insp_outer_vb);

	empty_inspector_label = memnew(Label(TTR("Select a node in the Visual Graph to edit its speaker, dialogue lines, portrait moods, and outgoing choices.")));
	empty_inspector_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_inspector_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_inspector_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_inspector_label->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	insp_outer_vb->add_child(empty_inspector_label);

	inspector_content_vb = memnew(VBoxContainer);
	inspector_content_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	inspector_content_vb->add_theme_constant_override("separation", int(10 * EDSCALE));
	inspector_content_vb->set_visible(false);
	insp_outer_vb->add_child(inspector_content_vb);

	insp_node_id_label = memnew(Label);
	insp_node_id_label->set_theme_type_variation("HeaderMedium");
	inspector_content_vb->add_child(insp_node_id_label);

	FlowContainer *node_actions_flow = memnew(FlowContainer);
	node_actions_flow->add_theme_constant_override("h_separation", int(6 * EDSCALE));
	node_actions_flow->add_theme_constant_override("v_separation", int(6 * EDSCALE));
	inspector_content_vb->add_child(node_actions_flow);

	insp_set_start_btn = memnew(Button(TTR("Set as Start Node")));
	insp_set_start_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_insp_set_start_pressed));
	node_actions_flow->add_child(insp_set_start_btn);

	insp_jump_yaml_btn = memnew(Button(TTR("Locate in YAML")));
	insp_jump_yaml_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_insp_jump_yaml_pressed));
	node_actions_flow->add_child(insp_jump_yaml_btn);

	insp_delete_node_btn = memnew(Button(TTR("Delete Node")));
	insp_delete_node_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_insp_delete_node_pressed));
	node_actions_flow->add_child(insp_delete_node_btn);

	inspector_content_vb->add_child(memnew(HSeparator));

	// Speaker & Portrait Box
	Label *spk_hdr = memnew(Label(TTR("Speaker & Portrait")));
	spk_hdr->set_theme_type_variation("HeaderSmall");
	inspector_content_vb->add_child(spk_hdr);

	HBoxContainer *spk_hb = memnew(HBoxContainer);
	spk_hb->add_theme_constant_override("separation", int(10 * EDSCALE));
	inspector_content_vb->add_child(spk_hb);

	insp_portrait_preview = memnew(TextureRect);
	insp_portrait_preview->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	insp_portrait_preview->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	insp_portrait_preview->set_custom_minimum_size(Size2(64 * EDSCALE, 64 * EDSCALE));
	spk_hb->add_child(insp_portrait_preview);

	VBoxContainer *spk_fields_vb = memnew(VBoxContainer);
	spk_fields_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	spk_fields_vb->add_theme_constant_override("separation", int(4 * EDSCALE));
	spk_hb->add_child(spk_fields_vb);

	insp_speaker_option = memnew(OptionButton);
	insp_speaker_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	insp_speaker_option->connect(SceneStringName(item_selected), callable_mp(this, &GoetheEditorWorkspace::_on_insp_speaker_selected));
	spk_fields_vb->add_child(insp_speaker_option);

	insp_speaker_custom_edit = memnew(LineEdit);
	insp_speaker_custom_edit->set_placeholder(TTR("Speaker ID (press Enter)"));
	insp_speaker_custom_edit->connect(SceneStringName(text_submitted), callable_mp(this, &GoetheEditorWorkspace::_on_insp_speaker_custom_submitted));
	spk_fields_vb->add_child(insp_speaker_custom_edit);

	insp_mood_preview_option = memnew(OptionButton);
	insp_mood_preview_option->set_tooltip_text(TTR("Preview portrait moods registered for this speaker in .gproj.yaml"));
	insp_mood_preview_option->connect(SceneStringName(item_selected), callable_mp(this, &GoetheEditorWorkspace::_on_insp_mood_preview_selected));
	spk_fields_vb->add_child(insp_mood_preview_option);

	inspector_content_vb->add_child(memnew(HSeparator));

	// Lines Section
	HBoxContainer *lines_hdr_hb = memnew(HBoxContainer);
	inspector_content_vb->add_child(lines_hdr_hb);

	Label *lines_hdr = memnew(Label(TTR("Dialogue Lines")));
	lines_hdr->set_theme_type_variation("HeaderSmall");
	lines_hdr->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	lines_hdr_hb->add_child(lines_hdr);

	insp_add_line_btn = memnew(Button(TTR("+ Line")));
	insp_add_line_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_mutate_add_node_line).bind(String()));
	lines_hdr_hb->add_child(insp_add_line_btn);

	insp_lines_vb = memnew(VBoxContainer);
	insp_lines_vb->add_theme_constant_override("separation", int(8 * EDSCALE));
	inspector_content_vb->add_child(insp_lines_vb);

	inspector_content_vb->add_child(memnew(HSeparator));

	// Choices Section
	HBoxContainer *choices_hdr_hb = memnew(HBoxContainer);
	inspector_content_vb->add_child(choices_hdr_hb);

	Label *choices_hdr = memnew(Label(TTR("Player Choices & Branches")));
	choices_hdr->set_theme_type_variation("HeaderSmall");
	choices_hdr->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	choices_hdr_hb->add_child(choices_hdr);

	insp_add_choice_btn = memnew(Button(TTR("+ Choice")));
	insp_add_choice_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_mutate_add_choice).bind(String()));
	choices_hdr_hb->add_child(insp_add_choice_btn);

	insp_choices_vb = memnew(VBoxContainer);
	insp_choices_vb->add_theme_constant_override("separation", int(8 * EDSCALE));
	inspector_content_vb->add_child(insp_choices_vb);

	// Right Tab 1: Live Simulator
	ScrollContainer *sim_scroll = memnew(ScrollContainer);
	sim_scroll->set_name(TTRC("Playtest"));
	sim_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	sim_scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	sim_scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	right_tabs->add_child(sim_scroll);

	MarginContainer *sim_margin = memnew(MarginContainer);
	sim_margin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	sim_margin->add_theme_constant_override("margin_left", int(10 * EDSCALE));
	sim_margin->add_theme_constant_override("margin_top", int(10 * EDSCALE));
	sim_margin->add_theme_constant_override("margin_right", int(10 * EDSCALE));
	sim_margin->add_theme_constant_override("margin_bottom", int(10 * EDSCALE));
	sim_scroll->add_child(sim_margin);

	VBoxContainer *sim_vb = memnew(VBoxContainer);
	sim_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	sim_vb->add_theme_constant_override("separation", int(10 * EDSCALE));
	sim_margin->add_child(sim_vb);

	HBoxContainer *sim_ctrl_hb = memnew(HBoxContainer);
	sim_ctrl_hb->add_theme_constant_override("separation", int(6 * EDSCALE));
	sim_vb->add_child(sim_ctrl_hb);

	sim_start_btn = memnew(Button(TTR("Start / Restart")));
	sim_start_btn->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	sim_start_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_sim_start_pressed));
	sim_ctrl_hb->add_child(sim_start_btn);

	sim_step_btn = memnew(Button(TTR("Advance")));
	sim_step_btn->set_disabled(true);
	sim_step_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_sim_step_pressed));
	sim_ctrl_hb->add_child(sim_step_btn);

	sim_stop_btn = memnew(Button(TTR("Stop")));
	sim_stop_btn->set_disabled(true);
	sim_stop_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_sim_stop_pressed));
	sim_ctrl_hb->add_child(sim_stop_btn);

	// Visual Novel Stage Card
	sim_stage_card = memnew(PanelContainer);
	sim_stage_card->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	sim_vb->add_child(sim_stage_card);

	VBoxContainer *stage_vb = memnew(VBoxContainer);
	stage_vb->add_theme_constant_override("separation", int(8 * EDSCALE));
	sim_stage_card->add_child(stage_vb);

	HBoxContainer *stage_top_hb = memnew(HBoxContainer);
	stage_top_hb->add_theme_constant_override("separation", int(10 * EDSCALE));
	stage_vb->add_child(stage_top_hb);

	sim_portrait_rect = memnew(TextureRect);
	sim_portrait_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	sim_portrait_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	sim_portrait_rect->set_custom_minimum_size(Size2(72 * EDSCALE, 72 * EDSCALE));
	stage_top_hb->add_child(sim_portrait_rect);

	VBoxContainer *stage_meta_vb = memnew(VBoxContainer);
	stage_meta_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	stage_meta_vb->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	stage_top_hb->add_child(stage_meta_vb);

	sim_speaker_label = memnew(Label(TTR("Ready to Playtest")));
	sim_speaker_label->set_theme_type_variation("HeaderSmall");
	stage_meta_vb->add_child(sim_speaker_label);

	sim_node_badge_label = memnew(Label(TTR("Press 'Start / Restart' to run GoetheDialogueRunner")));
	sim_node_badge_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	stage_meta_vb->add_child(sim_node_badge_label);

	sim_dialogue_text = memnew(RichTextLabel);
	sim_dialogue_text->set_fit_content(true);
	sim_dialogue_text->set_custom_minimum_size(Size2(0, 68 * EDSCALE));
	sim_dialogue_text->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	stage_vb->add_child(sim_dialogue_text);

	sim_choices_vb = memnew(VBoxContainer);
	sim_choices_vb->add_theme_constant_override("separation", int(6 * EDSCALE));
	stage_vb->add_child(sim_choices_vb);

	sim_vb->add_child(memnew(HSeparator));

	// Sandbox Flags & Inventory Toggles
	Label *flags_hdr = memnew(Label(TTR("Sandbox Flags & Inventory")));
	flags_hdr->set_theme_type_variation("HeaderSmall");
	sim_vb->add_child(flags_hdr);

	sim_flags_vb = memnew(VBoxContainer);
	sim_flags_vb->add_theme_constant_override("separation", int(4 * EDSCALE));
	sim_vb->add_child(sim_flags_vb);

	HBoxContainer *add_flag_hb = memnew(HBoxContainer);
	add_flag_hb->add_theme_constant_override("separation", int(6 * EDSCALE));
	sim_vb->add_child(add_flag_hb);

	sim_new_flag_edit = memnew(LineEdit);
	sim_new_flag_edit->set_placeholder(TTR("Custom flag key (e.g. quest.done)"));
	sim_new_flag_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	sim_new_flag_edit->connect(SceneStringName(text_submitted), callable_mp(this, &GoetheEditorWorkspace::_on_sim_add_custom_flag).unbind(1));
	add_flag_hb->add_child(sim_new_flag_edit);

	sim_add_flag_btn = memnew(Button(TTR("Add")));
	sim_add_flag_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_sim_add_custom_flag));
	add_flag_hb->add_child(sim_add_flag_btn);

	sim_vb->add_child(memnew(HSeparator));

	Label *log_hdr = memnew(Label(TTR("Runner Event & Effect Log")));
	log_hdr->set_theme_type_variation("HeaderSmall");
	sim_vb->add_child(log_hdr);

	sim_log_label = memnew(RichTextLabel);
	sim_log_label->set_custom_minimum_size(Size2(0, 120 * EDSCALE));
	sim_log_label->set_scroll_follow(true);
	sim_vb->add_child(sim_log_label);

	// ------------------------------------------------------------------------
	// 3. Modal Dialogs
	// ------------------------------------------------------------------------
	open_gproj_dialog = memnew(EditorFileDialog);
	open_gproj_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	open_gproj_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	open_gproj_dialog->set_title(TTR("Open Goethe Narrative Project (.gproj.yaml)"));
	open_gproj_dialog->add_filter("*.gproj.yaml, *.gproj.yml", TTR("Goethe Project Manifest"));
	open_gproj_dialog->connect("file_selected", callable_mp(this, &GoetheEditorWorkspace::_on_gproj_file_selected));
	add_child(open_gproj_dialog);

	open_yaml_dialog = memnew(EditorFileDialog);
	open_yaml_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	open_yaml_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	open_yaml_dialog->set_title(TTR("Open Goethe Dialogue YAML"));
	open_yaml_dialog->add_filter("*.yaml, *.yml", TTR("Goethe Dialogue YAML"));
	open_yaml_dialog->connect("file_selected", callable_mp(this, &GoetheEditorWorkspace::_on_yaml_file_selected));
	add_child(open_yaml_dialog);

	new_scene_dialog = memnew(EditorFileDialog);
	new_scene_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	new_scene_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	new_scene_dialog->set_title(TTR("Create New Goethe Dialogue Scene"));
	new_scene_dialog->add_filter("*.yaml", TTR("Goethe Dialogue YAML"));
	new_scene_dialog->connect("file_selected", callable_mp(this, &GoetheEditorWorkspace::_on_new_scene_file_selected));
	add_child(new_scene_dialog);

	add_node_dialog = memnew(AcceptDialog);
	add_node_dialog->set_title(TTR("Add Dialogue Node"));
	add_node_dialog->set_ok_button_text(TTR("Create Node"));
	add_node_dialog->set_min_size(Size2(400 * EDSCALE, 0));
	add_node_dialog->connect(SceneStringName(confirmed), callable_mp(this, &GoetheEditorWorkspace::_on_add_node_confirmed));
	add_child(add_node_dialog);

	GridContainer *add_grid = memnew(GridContainer);
	add_grid->set_columns(2);
	add_grid->add_theme_constant_override("h_separation", int(8 * EDSCALE));
	add_grid->add_theme_constant_override("v_separation", int(8 * EDSCALE));
	add_node_dialog->add_child(add_grid);

	add_grid->add_child(memnew(Label(TTR("Node ID:"))));
	add_node_id_edit = memnew(LineEdit);
	add_node_id_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	add_grid->add_child(add_node_id_edit);

	add_grid->add_child(memnew(Label(TTR("Speaker:"))));
	add_node_speaker_opt = memnew(OptionButton);
	add_node_speaker_opt->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	add_grid->add_child(add_node_speaker_opt);

	add_grid->add_child(memnew(Label(TTR("Opening Line:"))));
	add_node_line_edit = memnew(LineEdit);
	add_node_line_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	add_grid->add_child(add_node_line_edit);
}

GoetheEditorWorkspace::~GoetheEditorWorkspace() {
	if (sim_runner.is_valid()) {
		sim_runner->set_context(nullptr);
	}
	if (sandbox_ctx) {
		memdelete(sandbox_ctx);
		sandbox_ctx = nullptr;
	}
}

void GoetheEditorWorkspace::_bind_methods() {
}

void GoetheEditorWorkspace::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_apply_theme_styles();
			_setup_yaml_highlighter();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree() && !initial_scan_done) {
				initial_scan_done = true;
				_scan_workspace_for_goethe();
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_apply_theme_styles();
			_setup_yaml_highlighter();
			_rebuild_cast_cards();
			if (!current_file_path.is_empty() && !current_is_manifest) {
				_rebuild_graph(false);
				_rebuild_node_inspector();
			}
		} break;
	}
}

void GoetheEditorWorkspace::shortcut_input(const Ref<InputEvent> &p_event) {
	if (!is_visible_in_tree()) {
		return;
	}
	Ref<InputEventKey> k = p_event;
	if (k.is_valid() && k->is_pressed() && !k->is_echo()) {
		if (k->is_command_or_control_pressed() && k->get_keycode() == Key::S) {
			if (is_dirty && !current_file_path.is_empty()) {
				save_current_file();
				accept_event();
			}
		}
	}
}

void GoetheEditorWorkspace::_apply_theme_styles() {
	if (!is_inside_tree()) {
		return;
	}
	const Color base_col = get_theme_color(SNAME("base_color"), EditorStringName(Editor));
	const Color dark_col = get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor));
	const Color accent_col = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color muted_col = get_theme_color(SNAME("font_placeholder_color"), EditorStringName(Editor));
	const bool is_dark = base_col.get_luminance() < 0.5f;
	const Color elevated = is_dark ? base_col.lightened(0.045f) : base_col.darkened(0.03f);
	const Color border = is_dark ? base_col.lightened(0.13f) : base_col.darkened(0.12f);
	const int bpx = MAX(1, int(Math::round(EDSCALE)));
	const int rad = int(6 * EDSCALE);

	const Ref<Font> bold_font = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	const Ref<Font> source_font = get_theme_font(SNAME("source"), EditorStringName(EditorFonts));
	const int main_sz = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	const int small_sz = MAX(10, int(main_sz * 0.85f));

	top_bar_panel->add_theme_style_override(SceneStringName(panel), _make_box(elevated, border, rad, 10 * EDSCALE, 6 * EDSCALE, bpx));
	project_badge_label->add_theme_font_override(SceneStringName(font), bold_font);
	active_file_label->add_theme_font_override(SceneStringName(font), source_font);
	active_file_label->add_theme_font_size_override(SceneStringName(font_size), small_sz);
	active_file_label->add_theme_color_override(SceneStringName(font_color), accent_col);

	yaml_panel->add_theme_style_override(SceneStringName(panel), _make_box(dark_col, border, rad, 8 * EDSCALE, 6 * EDSCALE, bpx));
	yaml_editor->add_theme_font_override(SceneStringName(font), source_font);
	yaml_editor->add_theme_font_size_override(SceneStringName(font_size), get_theme_font_size(SNAME("source_size"), EditorStringName(EditorFonts)));

	sim_stage_card->add_theme_style_override(SceneStringName(panel),
			_make_box(dark_col, Color(accent_col.r, accent_col.g, accent_col.b, 0.45f), int(8 * EDSCALE), 12 * EDSCALE, 12 * EDSCALE, bpx));
	sim_node_badge_label->add_theme_font_override(SceneStringName(font), source_font);
	sim_node_badge_label->add_theme_font_size_override(SceneStringName(font_size), small_sz);
	sim_node_badge_label->add_theme_color_override(SceneStringName(font_color), muted_col);
	sim_log_label->add_theme_font_override("normal_font", source_font);
	sim_log_label->add_theme_font_size_override("normal_font_size", small_sz);
	empty_inspector_label->add_theme_color_override(SceneStringName(font_color), muted_col);

	open_gproj_button->set_button_icon(get_editor_theme_icon(SNAME("Folder")));
	new_scene_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	open_yaml_button->set_button_icon(get_editor_theme_icon(SNAME("Load")));
	save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
	reload_button->set_button_icon(get_editor_theme_icon(SNAME("Reload")));
	auto_layout_button->set_button_icon(get_editor_theme_icon(SNAME("Grid")));
	add_node_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	simulate_button->set_button_icon(get_editor_theme_icon(SNAME("Play")));

	scene_filter_edit->set_right_icon(get_editor_theme_icon(SNAME("Search")));
	cast_filter_edit->set_right_icon(get_editor_theme_icon(SNAME("Search")));

	insp_set_start_btn->set_button_icon(get_editor_theme_icon(SNAME("PlayStart")));
	insp_jump_yaml_btn->set_button_icon(get_editor_theme_icon(SNAME("Script")));
	insp_delete_node_btn->set_button_icon(get_editor_theme_icon(SNAME("Remove")));

	sim_start_btn->set_button_icon(get_editor_theme_icon(SNAME("Play")));
	sim_step_btn->set_button_icon(get_editor_theme_icon(SNAME("Forward")));
	sim_stop_btn->set_button_icon(get_editor_theme_icon(SNAME("Stop")));
}

void GoetheEditorWorkspace::_setup_yaml_highlighter() {
	if (!is_inside_tree()) {
		return;
	}
	if (yaml_highlighter.is_null()) {
		yaml_highlighter.instantiate();
	}
	yaml_highlighter->clear_keyword_colors();
	yaml_highlighter->clear_color_regions();

	const Color accent_col = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color success_col = get_theme_color(SNAME("success_color"), EditorStringName(Editor));
	const Color warn_col = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	const Color muted_col = get_theme_color(SNAME("font_placeholder_color"), EditorStringName(Editor));
	const Color sky_col = Color(0.55f, 0.78f, 0.96f);

	yaml_highlighter->set_number_color(warn_col);
	yaml_highlighter->set_symbol_color(muted_col.lightened(0.2f));
	yaml_highlighter->set_function_color(accent_col);
	yaml_highlighter->set_member_variable_color(accent_col);

	yaml_highlighter->add_color_region("#", "", muted_col, true);
	yaml_highlighter->add_color_region("\"", "\"", success_col.lightened(0.22f), false);
	yaml_highlighter->add_color_region("'", "'", success_col.lightened(0.22f), false);

	const char *schema_keys[] = {
		"kind", "id", "metadata", "title", "location", "startNode", "nodes",
		"speaker", "line", "lines", "text", "portrait", "mood", "choices", "to",
		"once", "conditions", "effects", "type", "target", "params", "all", "any",
		"not", "flag", "var", "inventoryHas", "tags", "characters", "scenes",
		"display_name", "role", "color_hex", "file_path", "default_locale"
	};
	for (const char *kw : schema_keys) {
		yaml_highlighter->add_keyword_color(kw, accent_col);
	}

	const char *effect_And_const_keys[] = {
		"true", "false", "null", "dialogue", "NOTIFY", "SET_FLAG", "SET_VAR",
		"QUEST_ADD", "QUEST_COMPLETE", "PLAY_SFX", "PLAY_MUSIC", "TELEPORT", "END"
	};
	for (const char *kw : effect_And_const_keys) {
		yaml_highlighter->add_keyword_color(kw, sky_col);
	}

	yaml_editor->set_syntax_highlighter(yaml_highlighter);
}

bool GoetheEditorWorkspace::looks_like_goethe_file(const String &p_path) {
	String lower = p_path.to_lower();
	if (lower.ends_with(".gproj.yaml") || lower.ends_with(".gproj.yml")) {
		return true;
	}
	if (!lower.ends_with(".yaml") && !lower.ends_with(".yml")) {
		return false;
	}
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (f.is_null() || err != OK) {
		return false;
	}
	// Read first 1.5 KB to inspect header keys quickly
	PackedByteArray buf = f->get_buffer(MIN((int64_t)1536, (int64_t)f->get_length()));
	String head;
	head.append_utf8((const char *)buf.ptr(), buf.size());
	return head.contains("kind: dialogue") || (head.contains("startNode:") && head.contains("nodes:"));
}

Ref<Texture2D> GoetheEditorWorkspace::_load_portrait_texture(const String &p_character_id, const String &p_mood) {
	if (p_character_id.is_empty() || !project.is_valid() || !project->is_loaded()) {
		return Ref<Texture2D>();
	}
	String rel_or_res = project->get_portrait_path(p_character_id, p_mood);
	if (rel_or_res.is_empty() && !p_mood.is_empty()) {
		rel_or_res = project->get_portrait_path(p_character_id, String());
	}
	if (rel_or_res.is_empty()) {
		return Ref<Texture2D>();
	}

	String res_path = rel_or_res;
	if (!res_path.begins_with("res://") && !res_path.is_absolute_path()) {
		res_path = loaded_gproj_path.get_base_dir().path_join(rel_or_res).simplify_path();
	}

	if (portrait_cache.has(res_path)) {
		return portrait_cache[res_path];
	}

	Ref<Texture2D> tex;
	if (ResourceLoader::exists(res_path)) {
		Ref<Resource> loaded = ResourceLoader::load(res_path);
		tex = loaded;
	}
	if (tex.is_null() && ProjectSettings::get_singleton()) {
		String abs_path = ProjectSettings::get_singleton()->globalize_path(res_path);
		if (FileAccess::exists(abs_path)) {
			Ref<Image> img = Image::load_from_file(abs_path);
			if (img.is_valid() && !img->is_empty()) {
				tex = ImageTexture::create_from_image(img);
			}
		}
	}
	if (tex.is_valid()) {
		portrait_cache[res_path] = tex;
	}
	return tex;
}

Color GoetheEditorWorkspace::_get_speaker_color(const String &p_speaker_id) const {
	if (!p_speaker_id.is_empty() && project.is_valid() && project->is_loaded() && project->has_character(p_speaker_id)) {
		Dictionary ch = project->get_character(p_speaker_id);
		String hex = String(ch.get("color_hex", String())).strip_edges();
		if (!hex.is_empty() && Color::html_is_valid(hex)) {
			return Color::html(hex);
		}
	}
	if (is_inside_tree()) {
		return get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	}
	return Color(0.84f, 0.72f, 0.48f);
}

String GoetheEditorWorkspace::_get_speaker_display_name(const String &p_speaker_id) const {
	if (p_speaker_id.is_empty()) {
		return TTR("(Narrator)");
	}
	if (project.is_valid() && project->is_loaded() && project->has_character(p_speaker_id)) {
		Dictionary ch = project->get_character(p_speaker_id);
		String disp = String(ch.get("display_name", String())).strip_edges();
		if (!disp.is_empty()) {
			return disp;
		}
	}
	return p_speaker_id;
}

void GoetheEditorWorkspace::_scan_dir_recursive(const String &p_dir, String &r_first_gproj, Vector<String> &r_yaml_files) const {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	da->list_dir_begin();
	String item = da->get_next();
	while (!item.is_empty()) {
		if (item != "." && item != ".." && !item.begins_with(".")) {
			String full = p_dir.path_join(item);
			if (da->current_is_dir()) {
				if (item != "addons" && item != "build" && item != ".godot") {
					_scan_dir_recursive(full, r_first_gproj, r_yaml_files);
				}
			} else {
				String lower = item.to_lower();
				if ((lower.ends_with(".gproj.yaml") || lower.ends_with(".gproj.yml")) && r_first_gproj.is_empty()) {
					r_first_gproj = full;
				} else if (lower.ends_with(".yaml") || lower.ends_with(".yml")) {
					if (looks_like_goethe_file(full)) {
						r_yaml_files.push_back(full);
					}
				}
			}
		}
		item = da->get_next();
	}
	da->list_dir_end();
}

void GoetheEditorWorkspace::_scan_workspace_for_goethe() {
	String found_gproj;
	Vector<String> loose_yamls;
	_scan_dir_recursive("res://", found_gproj, loose_yamls);

	if (!found_gproj.is_empty()) {
		open_project_manifest(found_gproj, current_file_path.is_empty());
		// Append any extra dialogue YAMLs in res:// not listed in .gproj.yaml
		bool added_extra = false;
		for (const String &yp : loose_yamls) {
			bool already = false;
			for (const SceneEntry &se : scene_entries) {
				if (se.res_path == yp) {
					already = true;
					break;
				}
			}
			if (!already) {
				SceneEntry extra;
				extra.id = yp.get_file().get_basename();
				extra.title = yp.get_file();
				extra.res_path = yp;
				scene_entries.push_back(extra);
				added_extra = true;
			}
		}
		if (added_extra) {
			_rebuild_scenes_list();
		}
	} else {
		scene_entries.clear();
		for (const String &yp : loose_yamls) {
			SceneEntry se;
			se.id = yp.get_file().get_basename();
			se.title = yp.get_file();
			se.res_path = yp;
			scene_entries.push_back(se);
		}
		_rebuild_scenes_list();
		_rebuild_cast_cards();
		if (current_file_path.is_empty() && !scene_entries.is_empty()) {
			open_dialogue_file(scene_entries[0].res_path);
		}
	}
}

bool GoetheEditorWorkspace::open_project_manifest(const String &p_path, bool p_open_first_scene) {
	portrait_cache.clear();
	Error err = project->load_from_file(p_path);
	if (err != OK) {
		_update_validation_pill(PackedStringArray(), project->get_last_error());
		return false;
	}
	loaded_gproj_path = p_path;
	String p_name = project->get_project_name();
	String p_ver = project->get_version();
	String p_loc = project->get_default_locale();

	String badge = p_name.is_empty() ? p_path.get_file() : p_name;
	if (!p_ver.is_empty()) {
		badge += " v" + p_ver;
	}
	if (!p_loc.is_empty()) {
		badge += " (" + p_loc + ")";
	}
	project_badge_label->set_text(badge);

	scene_entries.clear();
	// Entry 0: The .gproj.yaml manifest itself for direct editing!
	{
		SceneEntry manifest_entry;
		manifest_entry.id = "gproj";
		manifest_entry.title = p_path.get_file() + " [Manifest]";
		manifest_entry.chapter = TTR("Project & Cast");
		manifest_entry.res_path = p_path;
		manifest_entry.is_manifest = true;
		scene_entries.push_back(manifest_entry);
	}

	Array scenes = project->get_scenes();
	String first_scene_path;
	for (int i = 0; i < scenes.size(); i++) {
		if (scenes[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary sc = scenes[i];
		SceneEntry se;
		se.id = String(sc.get("id", String()));
		se.title = String(sc.get("title", se.id));
		se.chapter = String(sc.get("chapter", String()));
		se.status = String(sc.get("status", String()));
		String resolved = project->get_scene_path(se.id);
		if (resolved.is_empty()) {
			String fp = String(sc.get("file_path", String()));
			if (!fp.is_empty()) {
				resolved = p_path.get_base_dir().path_join(fp).simplify_path();
			}
		}
		se.res_path = resolved;
		scene_entries.push_back(se);
		if (first_scene_path.is_empty() && !resolved.is_empty() && FileAccess::exists(resolved)) {
			first_scene_path = resolved;
		}
	}

	_rebuild_scenes_list();
	_rebuild_cast_cards();

	if (p_open_first_scene && !first_scene_path.is_empty()) {
		return open_dialogue_file(first_scene_path);
	} else if (!p_open_first_scene) {
		return open_dialogue_file(p_path);
	}
	return true;
}

bool GoetheEditorWorkspace::open_dialogue_file(const String &p_path) {
	// Auto-discover sibling .gproj.yaml if no project is loaded yet
	if (loaded_gproj_path.is_empty()) {
		String dir = p_path.get_base_dir();
		Ref<DirAccess> da = DirAccess::open(dir);
		if (da.is_valid()) {
			da->list_dir_begin();
			String fn = da->get_next();
			while (!fn.is_empty()) {
				if (fn.to_lower().ends_with(".gproj.yaml") || fn.to_lower().ends_with(".gproj.yml")) {
					open_project_manifest(dir.path_join(fn), false);
					break;
				}
				fn = da->get_next();
			}
			da->list_dir_end();
		}
	}

	Error err = OK;
	String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		_update_validation_pill(PackedStringArray(), vformat(TTR("Could not open file: %s"), p_path));
		return false;
	}

	if (sim_runner.is_valid() && sim_runner->is_active()) {
		sim_runner->abort();
	}
	active_sim_node_id.clear();

	current_file_path = p_path;
	current_is_manifest = p_path.to_lower().ends_with(".gproj.yaml") || p_path.to_lower().ends_with(".gproj.yml");
	is_dirty = false;
	save_button->set_disabled(true);
	saved_node_offsets.clear();
	selected_node_id.clear();

	updating_yaml_programmatically = true;
	yaml_editor->set_text(text);
	yaml_editor->clear_undo_history();
	updating_yaml_programmatically = false;

	active_file_label->set_text(p_path);
	yaml_header_label->set_text(current_is_manifest ? TTR("Project Manifest (.gproj.yaml)") : TTR("Dialogue YAML Source"));

	if (current_is_manifest) {
		_on_view_mode_selected(VIEW_YAML_ONLY);
		mode_yaml_btn->set_pressed_no_signal(true);
		add_node_button->set_disabled(true);
		auto_layout_button->set_disabled(true);
		simulate_button->set_disabled(true);
	} else {
		if (view_mode == VIEW_YAML_ONLY) {
			_on_view_mode_selected(VIEW_GRAPH_ONLY);
			mode_graph_btn->set_pressed_no_signal(true);
		}
		add_node_button->set_disabled(false);
		auto_layout_button->set_disabled(false);
		simulate_button->set_disabled(false);
	}

	// Highlight matching item in scenes_list
	for (int i = 0; i < filtered_scene_indices.size(); i++) {
		int idx = filtered_scene_indices[i];
		if (idx >= 0 && idx < scene_entries.size() && scene_entries[idx].res_path == p_path) {
			scenes_list->select(i);
			break;
		}
	}

	_parse_and_refresh_from_buffer(false);
	_rebuild_sandbox_flags_from_yaml();
	return true;
}

bool GoetheEditorWorkspace::save_current_file() {
	if (current_file_path.is_empty()) {
		return false;
	}
	Ref<FileAccess> f = FileAccess::open(current_file_path, FileAccess::WRITE);
	if (f.is_null()) {
		_update_validation_pill(PackedStringArray(), vformat(TTR("Failed to save file: %s"), current_file_path));
		return false;
	}
	f->store_string(yaml_editor->get_text());
	f->flush();

	is_dirty = false;
	save_button->set_disabled(true);
	active_file_label->set_text(current_file_path);

	if (current_is_manifest) {
		open_project_manifest(current_file_path, false);
	} else {
		_parse_and_refresh_from_buffer(true);
	}

	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(current_file_path);
	}
	return true;
}

void GoetheEditorWorkspace::_rebuild_scenes_list() {
	if (!is_inside_tree()) {
		return;
	}
	scenes_list->clear();
	filtered_scene_indices.clear();
	String q = scene_filter_edit->get_text().strip_edges().to_lower();
	const String bullet = String(U" \u2022 ");

	for (int i = 0; i < scene_entries.size(); i++) {
		const SceneEntry &se = scene_entries[i];
		if (!q.is_empty()) {
			String hay = (se.id + " " + se.title + " " + se.chapter + " " + se.res_path).to_lower();
			if (!hay.contains(q)) {
				continue;
			}
		}
		String lbl = se.title.is_empty() ? se.id : se.title;
		if (!se.chapter.is_empty() && !se.is_manifest) {
			lbl += "\n" + se.id + bullet + se.chapter;
		} else if (!se.is_manifest) {
			lbl += "\n" + se.id;
		}
		Ref<Texture2D> ic = get_editor_theme_icon(se.is_manifest ? SNAME("Folder") : SNAME("ScriptExtend"));
		int item_idx = scenes_list->add_item(lbl, ic);
		scenes_list->set_item_tooltip(item_idx, se.res_path);
		filtered_scene_indices.push_back(i);
		if (se.res_path == current_file_path) {
			scenes_list->select(item_idx);
		}
	}
}

void GoetheEditorWorkspace::_rebuild_cast_cards() {
	if (!is_inside_tree()) {
		return;
	}
	while (cast_cards_vb->get_child_count() > 0) {
		Node *c = cast_cards_vb->get_child(0);
		cast_cards_vb->remove_child(c);
		memdelete(c);
	}

	if (project.is_null() || !project->is_loaded()) {
		Label *empty_lbl = memnew(Label(TTR("Open a .gproj.yaml manifest to view the cast bible & portraits.")));
		empty_lbl->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		cast_cards_vb->add_child(empty_lbl);
		return;
	}

	const Color base_col = get_theme_color(SNAME("base_color"), EditorStringName(Editor));
	const Color muted_col = get_theme_color(SNAME("font_placeholder_color"), EditorStringName(Editor));
	const Ref<Font> bold_font = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	const int main_sz = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	const int small_sz = MAX(10, int(main_sz * 0.84f));
	const bool is_dark = base_col.get_luminance() < 0.5f;
	const Color card_bg = is_dark ? base_col.lightened(0.03f) : base_col.darkened(0.02f);

	String q = cast_filter_edit->get_text().strip_edges().to_lower();
	PackedStringArray cids = project->get_character_ids();

	for (int i = 0; i < cids.size(); i++) {
		String cid = cids[i];
		Dictionary ch = project->get_character(cid);
		String disp = String(ch.get("display_name", cid));
		String role = String(ch.get("role", String()));
		String char_title = String(ch.get("title_or_occupation", String()));
		String speech = String(ch.get("speech_style", String()));
		Color c_col = _get_speaker_color(cid);

		if (!q.is_empty()) {
			String hay = (cid + " " + disp + " " + role + " " + char_title).to_lower();
			if (!hay.contains(q)) {
				continue;
			}
		}

		PanelContainer *card = memnew(PanelContainer);
		Ref<StyleBoxFlat> sb = _make_box(card_bg, Color(c_col.r, c_col.g, c_col.b, 0.50f), int(6 * EDSCALE), 8 * EDSCALE, 8 * EDSCALE, 1);
		sb->set_border_width(SIDE_LEFT, MAX(3, int(3 * EDSCALE)));
		card->add_theme_style_override(SceneStringName(panel), sb);

		HBoxContainer *hb = memnew(HBoxContainer);
		hb->add_theme_constant_override("separation", int(8 * EDSCALE));
		card->add_child(hb);

		TextureRect *tr = memnew(TextureRect);
		tr->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		tr->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
		tr->set_custom_minimum_size(Size2(44 * EDSCALE, 44 * EDSCALE));
		tr->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
		Ref<Texture2D> ptex = _load_portrait_texture(cid);
		if (ptex.is_valid()) {
			tr->set_texture(ptex);
		} else {
			tr->set_texture(get_editor_theme_icon(SNAME("Node")));
		}
		hb->add_child(tr);

		VBoxContainer *vb = memnew(VBoxContainer);
		vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		vb->add_theme_constant_override("separation", int(2 * EDSCALE));
		hb->add_child(vb);

		Label *name_l = memnew(Label(disp));
		name_l->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		name_l->add_theme_font_override(SceneStringName(font), bold_font);
		name_l->add_theme_color_override(SceneStringName(font_color), c_col.lightened(0.15f));
		vb->add_child(name_l);

		String sub = cid;
		if (!role.is_empty()) {
			sub += String(U" \u2022 ") + role;
		}
		if (!char_title.is_empty()) {
			sub += String(U" \u2022 ") + char_title;
		}
		Label *sub_l = memnew(Label(sub));
		sub_l->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		sub_l->add_theme_font_size_override(SceneStringName(font_size), small_sz);
		sub_l->add_theme_color_override(SceneStringName(font_color), muted_col);
		vb->add_child(sub_l);

		if (!speech.is_empty()) {
			Label *sp_l = memnew(Label(speech));
			sp_l->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
			sp_l->add_theme_font_size_override(SceneStringName(font_size), MAX(9, small_sz - 1));
			vb->add_child(sp_l);
		}

		cast_cards_vb->add_child(card);
	}
}

void GoetheEditorWorkspace::_parse_and_refresh_from_buffer(bool p_preserve_layout) {
	String yaml = yaml_editor->get_text();
	if (current_is_manifest) {
		Error err = project->load_from_yaml(yaml);
		if (err != OK) {
			_update_validation_pill(PackedStringArray(), project->get_last_error());
		} else {
			_update_validation_pill(PackedStringArray(), String());
			_rebuild_cast_cards();
		}
		return;
	}

	Error err = active_dialogue->load_from_yaml(yaml);
	if (err != OK) {
		_update_validation_pill(PackedStringArray(), active_dialogue->get_last_error());
		return;
	}

	PackedStringArray issues = active_dialogue->validate();
	_update_validation_pill(issues, String());
	_rebuild_graph(!p_preserve_layout);
	_rebuild_node_inspector();
}

void GoetheEditorWorkspace::_update_validation_pill(const PackedStringArray &p_issues, const String &p_parse_error) {
	if (!is_inside_tree()) {
		return;
	}
	const Color success_col = get_theme_color(SNAME("success_color"), EditorStringName(Editor));
	const Color warn_col = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	const Color error_col = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	const Ref<Font> bold_font = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	const int main_sz = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	const int pill_sz = MAX(10, int(main_sz * 0.82f));

	Color c = success_col;
	String txt;

	if (!p_parse_error.is_empty()) {
		c = error_col;
		txt = String(U"\u26A0 ") + TTR("YAML Error");
		error_banner->set_visible(true);
		error_banner->add_theme_style_override(SceneStringName(panel),
				_make_box(Color(c.r, c.g, c.b, 0.14f), Color(c.r, c.g, c.b, 0.55f), int(5 * EDSCALE), 10 * EDSCALE, 6 * EDSCALE, 1));
		error_banner_label->set_text(p_parse_error);
		error_banner_label->add_theme_color_override(SceneStringName(font_color), c.lightened(0.2f));
	} else if (!p_issues.is_empty()) {
		c = warn_col;
		txt = String(U"\u26A0 ") + vformat(TTR("%d validation warning(s)"), p_issues.size());
		error_banner->set_visible(true);
		error_banner->add_theme_style_override(SceneStringName(panel),
				_make_box(Color(c.r, c.g, c.b, 0.12f), Color(c.r, c.g, c.b, 0.48f), int(5 * EDSCALE), 10 * EDSCALE, 6 * EDSCALE, 1));
		String joined;
		for (int i = 0; i < p_issues.size(); i++) {
			if (i > 0) {
				joined += "\n";
			}
			joined += String(U"\u2022 ") + p_issues[i];
		}
		error_banner_label->set_text(joined);
		error_banner_label->add_theme_color_override(SceneStringName(font_color), c.lightened(0.15f));
	} else {
		c = success_col;
		if (current_is_manifest) {
			txt = String(U"\u2713 ") + TTR("Valid Project Manifest");
		} else {
			txt = String(U"\u2713 ") + vformat(TTR("Valid (%d nodes)"), int(active_dialogue->get_node_count()));
		}
		error_banner->set_visible(false);
	}

	validation_pill->add_theme_style_override(SceneStringName(panel),
			_make_box(Color(c.r, c.g, c.b, 0.16f), Color(c.r, c.g, c.b, 0.45f), int(4 * EDSCALE), 8 * EDSCALE, 3 * EDSCALE, 1));
	validation_label->set_text(txt);
	validation_label->add_theme_font_override(SceneStringName(font), bold_font);
	validation_label->add_theme_font_size_override(SceneStringName(font_size), pill_sz);
	validation_label->add_theme_color_override(SceneStringName(font_color), c.lightened(0.15f));
}

void GoetheEditorWorkspace::_compute_hierarchical_layout() {
	saved_node_offsets.clear();
	if (!active_dialogue.is_valid() || !active_dialogue->is_loaded()) {
		return;
	}

	PackedStringArray ids = active_dialogue->get_node_ids();
	if (ids.is_empty()) {
		return;
	}

	String start = active_dialogue->get_start_node();
	if (start.is_empty() || !ids.has(start)) {
		start = ids[0];
	}

	HashMap<String, int> depth_map;
	Vector<String> queue;
	depth_map[start] = 0;
	queue.push_back(start);

	bool uses_end = false;
	int head = 0;
	while (head < queue.size()) {
		String cur = queue[head++];
		int cur_d = depth_map[cur];
		Dictionary info = active_dialogue->get_node_info(cur);
		Array choices = info.get("choices", Array());
		for (int i = 0; i < choices.size(); i++) {
			Dictionary ch = choices[i];
			String to = String(ch.get("to", String())).strip_edges();
			if (to == "$END") {
				uses_end = true;
			} else if (!to.is_empty() && ids.has(to) && !depth_map.has(to)) {
				depth_map[to] = cur_d + 1;
				queue.push_back(to);
			}
		}
	}

	int max_d = 0;
	for (const KeyValue<String, int> &E : depth_map) {
		if (E.value > max_d) {
			max_d = E.value;
		}
	}

	// Place unreachable orphan nodes in column max_d + 1
	for (int i = 0; i < ids.size(); i++) {
		if (!depth_map.has(ids[i])) {
			depth_map[ids[i]] = max_d + 1;
		}
	}

	HashMap<int, int> col_counts;
	const float col_w = 370.0f * EDSCALE;
	const float row_h = 235.0f * EDSCALE;

	for (int i = 0; i < ids.size(); i++) {
		String nid = ids[i];
		int col = depth_map[nid];
		int row = col_counts.has(col) ? col_counts[col] : 0;
		col_counts[col] = row + 1;
		saved_node_offsets[nid] = Vector2(40.0f * EDSCALE + col * col_w, 40.0f * EDSCALE + row * row_h);
	}

	if (uses_end) {
		int end_col = max_d + 1;
		int end_row = col_counts.has(end_col) ? col_counts[end_col] : 0;
		saved_node_offsets["$END"] = Vector2(40.0f * EDSCALE + end_col * col_w, 60.0f * EDSCALE + end_row * row_h);
	}
}

void GoetheEditorWorkspace::_rebuild_graph(bool p_auto_layout_if_needed) {
	if (!is_inside_tree() || !active_dialogue.is_valid() || !active_dialogue->is_loaded()) {
		return;
	}

	graph_edit->clear_connections();
	for (int i = graph_edit->get_child_count() - 1; i >= 0; i--) {
		GraphNode *gn = Object::cast_to<GraphNode>(graph_edit->get_child(i));
		if (gn) {
			graph_edit->remove_child(gn);
			memdelete(gn);
		}
	}
	node_id_to_graph_name.clear();
	graph_name_to_node_id.clear();

	if (p_auto_layout_if_needed || saved_node_offsets.is_empty()) {
		_compute_hierarchical_layout();
	}

	const Color base_col = get_theme_color(SNAME("base_color"), EditorStringName(Editor));
	const Color dark_col = get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor));
	const Color accent_col = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color success_col = get_theme_color(SNAME("success_color"), EditorStringName(Editor));
	const Color muted_col = get_theme_color(SNAME("font_placeholder_color"), EditorStringName(Editor));
	const Ref<Font> bold_font = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	const int main_sz = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	const int small_sz = MAX(10, int(main_sz * 0.84f));

	PackedStringArray ids = active_dialogue->get_node_ids();
	String start_node = active_dialogue->get_start_node();
	bool has_end_target = false;

	for (int i = 0; i < ids.size(); i++) {
		String nid = ids[i];
		Dictionary info = active_dialogue->get_node_info(nid);
		String speaker = String(info.get("speaker", String()));
		Array lines = info.get("lines", Array());
		Array choices = info.get("choices", Array());
		bool is_start = (nid == start_node);
		bool is_sim_cur = (!active_sim_node_id.is_empty() && nid == active_sim_node_id);

		Color spk_col = _get_speaker_color(speaker);
		Color hdr_col = is_sim_cur ? success_col : (is_start ? accent_col : spk_col);

		GraphNode *gn = memnew(GraphNode);
		String safe_gname = "gnode_" + itos(i);
		gn->set_name(safe_gname);
		String title_txt = is_start ? (String(U"\u2605 ") + nid + " [START]") : nid;
		gn->set_title(title_txt);
		gn->set_custom_minimum_size(Size2(290 * EDSCALE, 0));

		Ref<StyleBoxFlat> tb_sb = _make_box(Color(hdr_col.r, hdr_col.g, hdr_col.b, 0.28f), hdr_col, int(6 * EDSCALE), 10 * EDSCALE, 6 * EDSCALE, 1);
		Ref<StyleBoxFlat> tb_sel = _make_box(Color(hdr_col.r, hdr_col.g, hdr_col.b, 0.45f), accent_col, int(6 * EDSCALE), 10 * EDSCALE, 6 * EDSCALE, 2);
		Ref<StyleBoxFlat> body_sb = _make_box(dark_col.lightened(0.03f), is_sim_cur ? success_col : base_col.lightened(0.14f), int(6 * EDSCALE), 10 * EDSCALE, 8 * EDSCALE, is_sim_cur ? 2 : 1);
		Ref<StyleBoxFlat> body_sel = _make_box(base_col.lightened(0.06f), accent_col, int(6 * EDSCALE), 10 * EDSCALE, 8 * EDSCALE, 2);
		gn->add_theme_style_override("titlebar", tb_sb);
		gn->add_theme_style_override("titlebar_selected", tb_sel);
		gn->add_theme_style_override(SceneStringName(panel), body_sb);
		gn->add_theme_style_override("panel_selected", body_sel);

		// Slot 0: Incoming port + Speaker & Line summary
		HBoxContainer *slot0_hb = memnew(HBoxContainer);
		slot0_hb->add_theme_constant_override("separation", int(8 * EDSCALE));
		gn->add_child(slot0_hb);

		Ref<Texture2D> ptex = _load_portrait_texture(speaker);
		if (ptex.is_valid()) {
			TextureRect *ptr = memnew(TextureRect);
			ptr->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
			ptr->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
			ptr->set_custom_minimum_size(Size2(38 * EDSCALE, 38 * EDSCALE));
			ptr->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
			ptr->set_texture(ptex);
			slot0_hb->add_child(ptr);
		}

		VBoxContainer *body_vb = memnew(VBoxContainer);
		body_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		body_vb->add_theme_constant_override("separation", int(3 * EDSCALE));
		slot0_hb->add_child(body_vb);

		String spk_disp = _get_speaker_display_name(speaker);
		if (lines.size() > 1) {
			spk_disp += vformat(TTR("  (%d variants)"), lines.size());
		}
		Label *spk_lbl = memnew(Label(spk_disp));
		spk_lbl->add_theme_font_override(SceneStringName(font), bold_font);
		spk_lbl->add_theme_font_size_override(SceneStringName(font_size), small_sz);
		spk_lbl->add_theme_color_override(SceneStringName(font_color), spk_col.lightened(0.18f));
		body_vb->add_child(spk_lbl);

		String preview_line = !lines.is_empty() ? String(lines[0]) : TTR("(empty line)");
		if (preview_line.length() > 120) {
			preview_line = preview_line.substr(0, 117) + "...";
		}
		Label *line_lbl = memnew(Label(preview_line));
		line_lbl->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		line_lbl->set_custom_minimum_size(Size2(220 * EDSCALE, 0));
		line_lbl->add_theme_font_size_override(SceneStringName(font_size), small_sz);
		body_vb->add_child(line_lbl);

		gn->set_slot(0, true, 0, accent_col, false, 0, accent_col);

		// Slots 1..N: Choices with right output ports
		for (int c = 0; c < choices.size(); c++) {
			Dictionary ch = choices[c];
			String c_txt = String(ch.get("text", ch.get("id", "choice")));
			String c_to = String(ch.get("to", String())).strip_edges();
			int fx_cnt = int(ch.get("effect_count", 0));
			if (c_to == "$END") {
				has_end_target = true;
			}
			if (c_txt.length() > 46) {
				c_txt = c_txt.substr(0, 43) + "...";
			}
			if (fx_cnt > 0) {
				c_txt += vformat(" [%dfx]", fx_cnt);
			}

			Label *ch_lbl = memnew(Label(String(U"\u25B8 ") + c_txt));
			ch_lbl->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
			ch_lbl->add_theme_font_size_override(SceneStringName(font_size), small_sz);
			ch_lbl->add_theme_color_override(SceneStringName(font_color), c_to == "$END" ? muted_col : accent_col.lightened(0.15f));
			gn->add_child(ch_lbl);

			Color port_col = (c_to == "$END") ? success_col : accent_col;
			gn->set_slot(c + 1, false, 0, accent_col, true, 0, port_col);
		}

		Vector2 pos = saved_node_offsets.has(nid) ? saved_node_offsets[nid] : Vector2((i % 3) * 340 * EDSCALE, (i / 3) * 220 * EDSCALE);
		gn->set_position_offset(pos);
		gn->connect("dragged", callable_mp(this, &GoetheEditorWorkspace::_on_graph_node_dragged).bind(nid));

		graph_edit->add_child(gn);
		node_id_to_graph_name[nid] = gn->get_name();
		graph_name_to_node_id[gn->get_name()] = nid;

		if (selected_node_id.is_empty() && is_start) {
			selected_node_id = nid;
		}
		if (nid == selected_node_id) {
			gn->set_selected(true);
		}
	}

	if (selected_node_id.is_empty() && !ids.is_empty()) {
		selected_node_id = ids[0];
	}

	// Optional terminal $END node
	if (has_end_target) {
		GraphNode *end_gn = memnew(GraphNode);
		end_gn->set_name("gnode_END");
		end_gn->set_title("$END [Complete]");
		end_gn->set_custom_minimum_size(Size2(160 * EDSCALE, 0));

		Ref<StyleBoxFlat> end_tb = _make_box(Color(success_col.r, success_col.g, success_col.b, 0.25f), success_col, int(6 * EDSCALE), 10 * EDSCALE, 6 * EDSCALE, 1);
		end_gn->add_theme_style_override("titlebar", end_tb);
		end_gn->add_theme_style_override("titlebar_selected", end_tb);

		Label *end_lbl = memnew(Label(TTR("Dialogue Ends")));
		end_lbl->add_theme_color_override(SceneStringName(font_color), muted_col);
		end_gn->add_child(end_lbl);
		end_gn->set_slot(0, true, 0, success_col, false, 0, success_col);

		Vector2 end_pos = saved_node_offsets.has("$END") ? saved_node_offsets["$END"] : Vector2(820 * EDSCALE, 80 * EDSCALE);
		end_gn->set_position_offset(end_pos);
		end_gn->connect("dragged", callable_mp(this, &GoetheEditorWorkspace::_on_graph_node_dragged).bind(String("$END")));

		graph_edit->add_child(end_gn);
		node_id_to_graph_name["$END"] = end_gn->get_name();
		graph_name_to_node_id[end_gn->get_name()] = "$END";
	}

	// Wire all choice transitions
	for (int i = 0; i < ids.size(); i++) {
		String nid = ids[i];
		if (!node_id_to_graph_name.has(nid)) {
			continue;
		}
		StringName from_gname = node_id_to_graph_name[nid];
		Dictionary info = active_dialogue->get_node_info(nid);
		Array choices = info.get("choices", Array());
		for (int c = 0; c < choices.size(); c++) {
			Dictionary ch = choices[c];
			String to = String(ch.get("to", String())).strip_edges();
			if (node_id_to_graph_name.has(to)) {
				graph_edit->connect_node(from_gname, c, node_id_to_graph_name[to], 0);
			}
		}
	}
}

void GoetheEditorWorkspace::_rebuild_node_inspector() {
	if (!is_inside_tree()) {
		return;
	}
	if (current_is_manifest || !active_dialogue.is_valid() || !active_dialogue->is_loaded() || selected_node_id.is_empty() || !active_dialogue->has_node(selected_node_id)) {
		empty_inspector_label->set_visible(true);
		inspector_content_vb->set_visible(false);
		return;
	}

	updating_inspector_programmatically = true;
	empty_inspector_label->set_visible(false);
	inspector_content_vb->set_visible(true);

	Dictionary info = active_dialogue->get_node_info(selected_node_id);
	String speaker = String(info.get("speaker", String()));
	bool is_start = (selected_node_id == active_dialogue->get_start_node());

	insp_node_id_label->set_text(is_start ? (String(U"\u2605 ") + selected_node_id + "  [startNode]") : selected_node_id);
	insp_set_start_btn->set_disabled(is_start);

	// Populate Speaker dropdown from GoetheProject cast
	insp_speaker_option->clear();
	insp_speaker_option->add_item(TTR("(None / Narrator)"), 0);
	insp_speaker_option->set_item_metadata(0, String());
	int matched_idx = speaker.is_empty() ? 0 : -1;

	if (project.is_valid() && project->is_loaded()) {
		PackedStringArray cids = project->get_character_ids();
		for (int i = 0; i < cids.size(); i++) {
			String cid = cids[i];
			String disp = _get_speaker_display_name(cid) + " (" + cid + ")";
			int idx = insp_speaker_option->get_item_count();
			insp_speaker_option->add_item(disp, idx);
			insp_speaker_option->set_item_metadata(idx, cid);
			if (cid == speaker) {
				matched_idx = idx;
			}
		}
	}
	int custom_idx = insp_speaker_option->get_item_count();
	insp_speaker_option->add_item(TTR("Custom Speaker ID..."), custom_idx);
	insp_speaker_option->set_item_metadata(custom_idx, String("__custom__"));

	if (matched_idx >= 0) {
		insp_speaker_option->select(matched_idx);
		insp_speaker_custom_edit->set_visible(false);
	} else {
		insp_speaker_option->select(custom_idx);
		insp_speaker_custom_edit->set_visible(true);
		insp_speaker_custom_edit->set_text(speaker);
	}

	// Mood preview dropdown
	insp_mood_preview_option->clear();
	const char *common_moods[] = { "neutral", "amused", "angry", "surprised", "sad", "skeptical" };
	for (int m = 0; m < 6; m++) {
		insp_mood_preview_option->add_item(String("Mood: ") + common_moods[m], m);
		insp_mood_preview_option->set_item_metadata(m, String(common_moods[m]));
	}
	Ref<Texture2D> ptex = _load_portrait_texture(speaker, "neutral");
	insp_portrait_preview->set_texture(ptex.is_valid() ? ptex : get_editor_theme_icon(SNAME("Node")));

	// Rebuild editable Dialogue Lines
	while (insp_lines_vb->get_child_count() > 0) {
		Node *c = insp_lines_vb->get_child(0);
		insp_lines_vb->remove_child(c);
		memdelete(c);
	}
	Array lines = info.get("lines", Array());
	for (int i = 0; i < lines.size(); i++) {
		VBoxContainer *l_box = memnew(VBoxContainer);
		l_box->add_theme_constant_override("separation", int(4 * EDSCALE));

		HBoxContainer *l_hdr = memnew(HBoxContainer);
		Label *l_lbl = memnew(Label(lines.size() > 1 ? vformat(TTR("Variant #%d"), i + 1) : TTR("Line Text")));
		l_lbl->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		l_hdr->add_child(l_lbl);

		TextEdit *te = memnew(TextEdit);
		te->set_text(String(lines[i]));
		te->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
		te->set_custom_minimum_size(Size2(0, 62 * EDSCALE));

		Button *apply_btn = memnew(Button(TTR("Apply Text")));
		apply_btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_insp_line_apply).bind(i, te));
		l_hdr->add_child(apply_btn);

		l_box->add_child(l_hdr);
		l_box->add_child(te);
		insp_lines_vb->add_child(l_box);
	}

	// Rebuild editable Choices
	while (insp_choices_vb->get_child_count() > 0) {
		Node *c = insp_choices_vb->get_child(0);
		insp_choices_vb->remove_child(c);
		memdelete(c);
	}
	Array choices = info.get("choices", Array());
	PackedStringArray all_nodes = active_dialogue->get_node_ids();

	for (int c = 0; c < choices.size(); c++) {
		Dictionary ch = choices[c];
		String c_id = String(ch.get("id", "choice"));
		String c_txt = String(ch.get("text", String()));
		String c_to = String(ch.get("to", "$END")).strip_edges();

		PanelContainer *c_card = memnew(PanelContainer);
		Color b_col = get_theme_color(SNAME("base_color"), EditorStringName(Editor));
		c_card->add_theme_style_override(SceneStringName(panel),
				_make_box(b_col.lightened(0.03f), b_col.lightened(0.12f), int(5 * EDSCALE), 8 * EDSCALE, 6 * EDSCALE, 1));

		VBoxContainer *c_vb = memnew(VBoxContainer);
		c_vb->add_theme_constant_override("separation", int(4 * EDSCALE));
		c_card->add_child(c_vb);

		Label *cid_lbl = memnew(Label(vformat(TTR("Choice #%d (%s)"), c + 1, c_id)));
		c_vb->add_child(cid_lbl);

		LineEdit *txt_edit = memnew(LineEdit);
		txt_edit->set_text(c_txt);
		txt_edit->set_placeholder(TTR("Choice label (press Enter to apply)"));
		txt_edit->connect(SceneStringName(text_submitted), callable_mp(this, &GoetheEditorWorkspace::_on_insp_choice_text_submitted).bind(c));
		c_vb->add_child(txt_edit);

		HBoxContainer *to_hb = memnew(HBoxContainer);
		to_hb->add_theme_constant_override("separation", int(6 * EDSCALE));
		to_hb->add_child(memnew(Label(TTR("Target:"))));

		OptionButton *to_opt = memnew(OptionButton);
		to_opt->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		to_opt->add_item("$END (End Dialogue)", 0);
		to_opt->set_item_metadata(0, String("$END"));
		int sel_to = 0;
		for (int n = 0; n < all_nodes.size(); n++) {
			int idx = to_opt->get_item_count();
			to_opt->add_item(all_nodes[n], idx);
			to_opt->set_item_metadata(idx, all_nodes[n]);
			if (all_nodes[n] == c_to) {
				sel_to = idx;
			}
		}
		to_opt->select(sel_to);
		to_opt->connect(SceneStringName(item_selected), callable_mp(this, &GoetheEditorWorkspace::_on_insp_choice_target_selected).bind(c, to_opt));
		to_hb->add_child(to_opt);
		c_vb->add_child(to_hb);

		insp_choices_vb->add_child(c_card);
	}

	updating_inspector_programmatically = false;
}

// ============================================================================
// Surgical Non-Destructive YAML Mutations
// ============================================================================

bool GoetheEditorWorkspace::_find_node_line_range(const PackedStringArray &p_lines, const String &p_node_id, int &r_start_line, int &r_end_line, int &r_item_indent) const {
	int nodes_line = -1;
	int nodes_indent = 0;
	for (int i = 0; i < p_lines.size(); i++) {
		String trimmed = p_lines[i].strip_edges();
		if (trimmed == "nodes:" || trimmed.begins_with("nodes: #")) {
			nodes_line = i;
			nodes_indent = _leading_spaces(p_lines[i]);
			break;
		}
	}
	if (nodes_line < 0) {
		return false;
	}

	int found_start = -1;
	int item_indent = -1;
	for (int i = nodes_line + 1; i < p_lines.size(); i++) {
		String raw = p_lines[i];
		String trimmed = raw.strip_edges();
		if (trimmed.is_empty() || trimmed.begins_with("#")) {
			continue;
		}
		int ind = _leading_spaces(raw);
		if (ind <= nodes_indent && !trimmed.begins_with("-")) {
			break;
		}
		if (trimmed.begins_with("- id:") || trimmed.begins_with("-  id:")) {
			if (item_indent < 0 || ind == item_indent) {
				item_indent = ind;
				int colon = trimmed.find_char(':');
				String val = _strip_yaml_scalar(trimmed.substr(colon + 1));
				if (val == p_node_id) {
					found_start = i;
					break;
				}
			}
		}
	}

	if (found_start < 0) {
		return false;
	}

	int found_end = p_lines.size();
	for (int i = found_start + 1; i < p_lines.size(); i++) {
		String raw = p_lines[i];
		String trimmed = raw.strip_edges();
		if (trimmed.is_empty() || trimmed.begins_with("#")) {
			continue;
		}
		int ind = _leading_spaces(raw);
		if (ind < item_indent) {
			found_end = i;
			break;
		}
		if (ind == item_indent && trimmed.begins_with("-")) {
			found_end = i;
			break;
		}
	}

	r_start_line = found_start;
	r_end_line = found_end;
	r_item_indent = item_indent;
	return true;
}

void GoetheEditorWorkspace::_apply_yaml_mutation(const String &p_new_yaml, bool p_reparse_immediately) {
	int v_scroll = yaml_editor->get_v_scroll();
	int caret_l = yaml_editor->get_caret_line();
	int caret_c = yaml_editor->get_caret_column();

	updating_yaml_programmatically = true;
	yaml_editor->set_text(p_new_yaml);
	yaml_editor->set_caret_line(MIN(caret_l, yaml_editor->get_line_count() - 1));
	yaml_editor->set_caret_column(caret_c);
	yaml_editor->set_v_scroll(v_scroll);
	updating_yaml_programmatically = false;

	is_dirty = true;
	save_button->set_disabled(false);
	if (!current_file_path.is_empty()) {
		active_file_label->set_text(current_file_path + " *");
	}

	if (p_reparse_immediately) {
		_parse_and_refresh_from_buffer(true);
		_rebuild_sandbox_flags_from_yaml();
	}
}

void GoetheEditorWorkspace::_jump_yaml_to_node(const String &p_node_id) {
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (_find_node_line_range(lines, p_node_id, st, en, ind)) {
		yaml_editor->set_caret_line(st);
		yaml_editor->center_viewport_to_caret();
	}
}

void GoetheEditorWorkspace::_mutate_set_start_node(const String &p_node_id) {
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	bool updated = false;
	int nodes_idx = -1;
	for (int i = 0; i < lines.size(); i++) {
		String t = lines[i].strip_edges();
		if (_leading_spaces(lines[i]) == 0 && t.begins_with("startNode:")) {
			lines.write[i] = "startNode: " + p_node_id;
			updated = true;
			break;
		}
		if (_leading_spaces(lines[i]) == 0 && t.begins_with("nodes:") && nodes_idx < 0) {
			nodes_idx = i;
		}
	}
	if (!updated) {
		if (nodes_idx >= 0) {
			lines.insert(nodes_idx, "startNode: " + p_node_id);
		} else {
			lines.push_back("startNode: " + p_node_id);
		}
	}
	_apply_yaml_mutation(_join_lines(lines));
}

void GoetheEditorWorkspace::_mutate_node_speaker(const String &p_node_id, const String &p_speaker) {
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (!_find_node_line_range(lines, p_node_id, st, en, ind)) {
		return;
	}
	int prop_ind = ind + 2;
	int spk_line = -1;
	for (int i = st + 1; i < en; i++) {
		if (_leading_spaces(lines[i]) == prop_ind && lines[i].strip_edges().begins_with("speaker:")) {
			spk_line = i;
			break;
		}
	}
	if (p_speaker.strip_edges().is_empty()) {
		if (spk_line >= 0) {
			lines.remove_at(spk_line);
		}
	} else if (spk_line >= 0) {
		lines.write[spk_line] = _repeat_spaces(prop_ind) + "speaker: " + p_speaker.strip_edges();
	} else {
		lines.insert(st + 1, _repeat_spaces(prop_ind) + "speaker: " + p_speaker.strip_edges());
	}
	_apply_yaml_mutation(_join_lines(lines));
}

void GoetheEditorWorkspace::_mutate_node_line_text(const String &p_node_id, int p_line_idx, const String &p_new_text) {
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (!_find_node_line_range(lines, p_node_id, st, en, ind)) {
		return;
	}
	int prop_ind = ind + 2;
	bool in_lines_section = false;
	int cur_text_idx = 0;

	for (int i = st + 1; i < en; i++) {
		String raw = lines[i];
		String t = raw.strip_edges();
		if (t.is_empty() || t.begins_with("#")) {
			continue;
		}
		int cur_ind = _leading_spaces(raw);
		if (cur_ind == prop_ind) {
			in_lines_section = (t.begins_with("line:") || t.begins_with("lines:"));
			if (t.begins_with("line:") && t.length() > 5 && !t.substr(5).strip_edges().begins_with("#")) {
				if (cur_text_idx == p_line_idx) {
					lines.write[i] = _repeat_spaces(prop_ind) + "line:\n" + _repeat_spaces(prop_ind + 2) + "text: " + _escape_yaml_double_quoted(p_new_text);
					_apply_yaml_mutation(_join_lines(lines));
					return;
				}
				cur_text_idx++;
			}
			continue;
		}
		if (in_lines_section && cur_ind > prop_ind) {
			if (t.begins_with("- text:")) {
				if (cur_text_idx == p_line_idx) {
					lines.write[i] = _repeat_spaces(cur_ind) + "- text: " + _escape_yaml_double_quoted(p_new_text);
					_apply_yaml_mutation(_join_lines(lines));
					return;
				}
				cur_text_idx++;
			} else if (t.begins_with("text:")) {
				if (cur_text_idx == p_line_idx) {
					lines.write[i] = _repeat_spaces(cur_ind) + "text: " + _escape_yaml_double_quoted(p_new_text);
					_apply_yaml_mutation(_join_lines(lines));
					return;
				}
				cur_text_idx++;
			}
		}
	}
}

void GoetheEditorWorkspace::_mutate_add_node_line(const String &p_unused) {
	(void)p_unused;
	if (selected_node_id.is_empty()) {
		return;
	}
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (!_find_node_line_range(lines, selected_node_id, st, en, ind)) {
		return;
	}
	int prop_ind = ind + 2;
	int lines_hdr = -1;
	int choices_hdr = -1;
	for (int i = st + 1; i < en; i++) {
		if (_leading_spaces(lines[i]) == prop_ind) {
			String t = lines[i].strip_edges();
			if (t.begins_with("lines:")) {
				lines_hdr = i;
			} else if (t.begins_with("choices:") && choices_hdr < 0) {
				choices_hdr = i;
			}
		}
	}
	int insert_at = (choices_hdr >= 0) ? choices_hdr : en;
	if (lines_hdr >= 0) {
		lines.insert(insert_at, _repeat_spaces(prop_ind + 2) + "- text: \"...\"");
	} else {
		lines.insert(insert_at, _repeat_spaces(prop_ind) + "lines:\n" + _repeat_spaces(prop_ind + 2) + "- text: \"...\"");
	}
	_apply_yaml_mutation(_join_lines(lines));
}

void GoetheEditorWorkspace::_mutate_choice_field(const String &p_node_id, int p_choice_idx, const String &p_field_key, const String &p_new_value, bool p_quote_value) {
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (!_find_node_line_range(lines, p_node_id, st, en, ind)) {
		return;
	}
	int prop_ind = ind + 2;
	int choices_line = -1;
	for (int i = st + 1; i < en; i++) {
		if (_leading_spaces(lines[i]) == prop_ind && lines[i].strip_edges().begins_with("choices:")) {
			choices_line = i;
			break;
		}
	}
	if (choices_line < 0) {
		return;
	}

	int choice_item_ind = -1;
	int cur_c = -1;
	int c_start = -1;
	int c_end = en;

	for (int i = choices_line + 1; i < en; i++) {
		String raw = lines[i];
		String t = raw.strip_edges();
		if (t.is_empty() || t.begins_with("#")) {
			continue;
		}
		int ci = _leading_spaces(raw);
		if (ci <= prop_ind && !t.begins_with("-")) {
			if (cur_c == p_choice_idx) {
				c_end = i;
			}
			break;
		}
		if (t.begins_with("-")) {
			if (choice_item_ind < 0 || ci == choice_item_ind) {
				choice_item_ind = ci;
				if (cur_c == p_choice_idx) {
					c_end = i;
					break;
				}
				cur_c++;
				if (cur_c == p_choice_idx) {
					c_start = i;
				}
			}
		}
	}

	if (c_start < 0) {
		return;
	}

	String formatted_val = p_quote_value ? _escape_yaml_double_quoted(p_new_value) : p_new_value.strip_edges();
	String target_prefix = p_field_key + ":";

	for (int i = c_start; i < c_end; i++) {
		String raw = lines[i];
		String t = raw.strip_edges();
		int ci = _leading_spaces(raw);
		if (i == c_start && t.begins_with("- " + target_prefix)) {
			lines.write[i] = _repeat_spaces(ci) + "- " + target_prefix + " " + formatted_val;
			_apply_yaml_mutation(_join_lines(lines));
			return;
		}
		if (ci == choice_item_ind + 2 && t.begins_with(target_prefix)) {
			lines.write[i] = _repeat_spaces(ci) + target_prefix + " " + formatted_val;
			_apply_yaml_mutation(_join_lines(lines));
			return;
		}
	}

	lines.insert(c_start + 1, _repeat_spaces(choice_item_ind + 2) + target_prefix + " " + formatted_val);
	_apply_yaml_mutation(_join_lines(lines));
}

void GoetheEditorWorkspace::_mutate_add_choice(const String &p_unused) {
	(void)p_unused;
	if (selected_node_id.is_empty()) {
		return;
	}
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (!_find_node_line_range(lines, selected_node_id, st, en, ind)) {
		return;
	}
	Dictionary info = active_dialogue->get_node_info(selected_node_id);
	int next_num = Array(info.get("choices", Array())).size() + 1;
	String cid = "choice_" + itos(next_num);

	int prop_ind = ind + 2;
	int choices_line = -1;
	for (int i = st + 1; i < en; i++) {
		if (_leading_spaces(lines[i]) == prop_ind && lines[i].strip_edges().begins_with("choices:")) {
			choices_line = i;
			break;
		}
	}

	String block;
	if (choices_line < 0) {
		block = _repeat_spaces(prop_ind) + "choices:\n";
	}
	block += _repeat_spaces(prop_ind + 2) + "- id: " + cid + "\n" +
			_repeat_spaces(prop_ind + 4) + "text: \"Continue\"\n" +
			_repeat_spaces(prop_ind + 4) + "to: $END";

	lines.insert(en, block);
	_apply_yaml_mutation(_join_lines(lines));
}

void GoetheEditorWorkspace::_mutate_add_dialogue_node(const String &p_node_id, const String &p_speaker, const String &p_initial_line) {
	String text = yaml_editor->get_text();
	if (!text.ends_with("\n")) {
		text += "\n";
	}
	String block = "\n  - id: " + p_node_id + "\n";
	if (!p_speaker.is_empty()) {
		block += "    speaker: " + p_speaker + "\n";
	}
	block += "    line:\n      text: " + _escape_yaml_double_quoted(p_initial_line.is_empty() ? String("...") : p_initial_line) + "\n";
	block += "    choices:\n      - id: continue\n        text: \"Continue\"\n        to: $END\n";

	selected_node_id = p_node_id;
	_apply_yaml_mutation(text + block);
	_jump_yaml_to_node(p_node_id);
}

void GoetheEditorWorkspace::_mutate_delete_dialogue_node(const String &p_node_id) {
	if (active_dialogue->get_node_count() <= 1) {
		return;
	}
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	int st = 0, en = 0, ind = 0;
	if (!_find_node_line_range(lines, p_node_id, st, en, ind)) {
		return;
	}
	for (int i = en - 1; i >= st; i--) {
		lines.remove_at(i);
	}
	selected_node_id.clear();
	_apply_yaml_mutation(_join_lines(lines));
}

// ============================================================================
// UI Event Handlers
// ============================================================================

void GoetheEditorWorkspace::_on_view_mode_selected(int p_mode) {
	view_mode = (ViewMode)p_mode;
	graph_panel->set_visible(view_mode == VIEW_GRAPH_ONLY || view_mode == VIEW_SPLIT);
	yaml_panel->set_visible(view_mode == VIEW_YAML_ONLY || view_mode == VIEW_SPLIT);
}

void GoetheEditorWorkspace::_on_open_gproj_pressed() {
	open_gproj_dialog->popup_file_dialog();
}

void GoetheEditorWorkspace::_on_gproj_file_selected(const String &p_path) {
	open_project_manifest(p_path, true);
}

void GoetheEditorWorkspace::_on_open_yaml_pressed() {
	open_yaml_dialog->popup_file_dialog();
}

void GoetheEditorWorkspace::_on_yaml_file_selected(const String &p_path) {
	open_dialogue_file(p_path);
}

void GoetheEditorWorkspace::_on_new_scene_pressed() {
	if (!loaded_gproj_path.is_empty()) {
		new_scene_dialog->set_current_dir(loaded_gproj_path.get_base_dir());
	}
	new_scene_dialog->set_current_file("new_dialogue.yaml");
	new_scene_dialog->popup_file_dialog();
}

void GoetheEditorWorkspace::_on_new_scene_file_selected(const String &p_path) {
	String dlg_id = p_path.get_file().get_basename();
	String default_spk;
	if (project.is_valid() && project->is_loaded() && !project->get_character_ids().is_empty()) {
		default_spk = project->get_character_ids()[0];
	}
	String starter = "kind: dialogue\nid: " + dlg_id + "\nmetadata:\n  title: \"" + dlg_id.capitalize() + "\"\nstartNode: opening\n\nnodes:\n  - id: opening\n";
	if (!default_spk.is_empty()) {
		starter += "    speaker: " + default_spk + "\n";
	}
	starter += "    line:\n      text: \"Hello, traveler.\"\n    choices:\n      - id: finish\n        text: \"Goodbye\"\n        to: $END\n";

	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(starter);
		f->flush();
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->scan();
		}
		SceneEntry se;
		se.id = dlg_id;
		se.title = p_path.get_file();
		se.res_path = p_path;
		scene_entries.push_back(se);
		_rebuild_scenes_list();
		open_dialogue_file(p_path);
	}
}

void GoetheEditorWorkspace::_on_save_pressed() {
	save_current_file();
}

void GoetheEditorWorkspace::_on_reload_pressed() {
	if (!current_file_path.is_empty()) {
		open_dialogue_file(current_file_path);
	} else {
		_scan_workspace_for_goethe();
	}
}

void GoetheEditorWorkspace::_on_scene_filter_changed(const String &p_text) {
	(void)p_text;
	_rebuild_scenes_list();
}

void GoetheEditorWorkspace::_on_scene_selected(int p_idx) {
	if (p_idx < 0 || p_idx >= filtered_scene_indices.size()) {
		return;
	}
	int data_idx = filtered_scene_indices[p_idx];
	if (data_idx < 0 || data_idx >= scene_entries.size()) {
		return;
	}
	String path = scene_entries[data_idx].res_path;
	if (!path.is_empty() && path != current_file_path) {
		if (is_dirty) {
			save_current_file();
		}
		open_dialogue_file(path);
	}
}

void GoetheEditorWorkspace::_on_cast_filter_changed(const String &p_text) {
	(void)p_text;
	_rebuild_cast_cards();
}

void GoetheEditorWorkspace::_on_yaml_text_changed() {
	if (updating_yaml_programmatically) {
		return;
	}
	is_dirty = true;
	save_button->set_disabled(false);
	if (!current_file_path.is_empty()) {
		active_file_label->set_text(current_file_path + " *");
	}
	yaml_debounce_timer->start();
}

void GoetheEditorWorkspace::_on_yaml_debounce_timeout() {
	_parse_and_refresh_from_buffer(true);
	_rebuild_sandbox_flags_from_yaml();
}

void GoetheEditorWorkspace::_on_graph_node_selected(Node *p_node) {
	if (!p_node) {
		return;
	}
	StringName gname = p_node->get_name();
	if (!graph_name_to_node_id.has(gname)) {
		return;
	}
	String nid = graph_name_to_node_id[gname];
	if (nid == "$END") {
		return;
	}
	selected_node_id = nid;
	_rebuild_node_inspector();
	right_tabs->set_current_tab(0);
}

void GoetheEditorWorkspace::_on_graph_connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	(void)p_to_port;
	if (!graph_name_to_node_id.has(p_from) || !graph_name_to_node_id.has(p_to)) {
		return;
	}
	String from_id = graph_name_to_node_id[p_from];
	String to_id = graph_name_to_node_id[p_to];
	if (from_id == "$END") {
		return;
	}
	_mutate_choice_field(from_id, p_from_port, "to", to_id, false);
}

void GoetheEditorWorkspace::_on_graph_disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	(void)p_to;
	(void)p_to_port;
	if (!graph_name_to_node_id.has(p_from)) {
		return;
	}
	String from_id = graph_name_to_node_id[p_from];
	_mutate_choice_field(from_id, p_from_port, "to", "$END", false);
}

void GoetheEditorWorkspace::_on_graph_node_dragged(const Vector2 &p_from, const Vector2 &p_to, const String &p_node_id) {
	(void)p_from;
	saved_node_offsets[p_node_id] = p_to;
}

void GoetheEditorWorkspace::_on_auto_layout_pressed() {
	_compute_hierarchical_layout();
	_rebuild_graph(false);
}

void GoetheEditorWorkspace::_on_add_node_pressed() {
	if (current_is_manifest || !active_dialogue.is_valid() || !active_dialogue->is_loaded()) {
		return;
	}
	int n = int(active_dialogue->get_node_count()) + 1;
	String candidate = "node_" + itos(n);
	while (active_dialogue->has_node(candidate)) {
		n++;
		candidate = "node_" + itos(n);
	}
	add_node_id_edit->set_text(candidate);
	add_node_line_edit->set_text("...");

	add_node_speaker_opt->clear();
	add_node_speaker_opt->add_item(TTR("(None / Narrator)"), 0);
	add_node_speaker_opt->set_item_metadata(0, String());
	if (project.is_valid() && project->is_loaded()) {
		PackedStringArray cids = project->get_character_ids();
		for (int i = 0; i < cids.size(); i++) {
			int idx = add_node_speaker_opt->get_item_count();
			add_node_speaker_opt->add_item(_get_speaker_display_name(cids[i]) + " (" + cids[i] + ")", idx);
			add_node_speaker_opt->set_item_metadata(idx, cids[i]);
		}
		if (add_node_speaker_opt->get_item_count() > 1) {
			add_node_speaker_opt->select(1);
		}
	}
	add_node_dialog->popup_centered();
}

void GoetheEditorWorkspace::_on_add_node_confirmed() {
	String nid = add_node_id_edit->get_text().strip_edges().replace(" ", "_");
	if (nid.is_empty() || active_dialogue->has_node(nid)) {
		return;
	}
	String spk = String(add_node_speaker_opt->get_selected_metadata());
	_mutate_add_dialogue_node(nid, spk, add_node_line_edit->get_text());
}

void GoetheEditorWorkspace::_on_insp_set_start_pressed() {
	if (!selected_node_id.is_empty()) {
		_mutate_set_start_node(selected_node_id);
	}
}

void GoetheEditorWorkspace::_on_insp_jump_yaml_pressed() {
	if (!selected_node_id.is_empty()) {
		if (view_mode == VIEW_GRAPH_ONLY) {
			_on_view_mode_selected(VIEW_SPLIT);
			mode_split_btn->set_pressed_no_signal(true);
		}
		_jump_yaml_to_node(selected_node_id);
	}
}

void GoetheEditorWorkspace::_on_insp_delete_node_pressed() {
	if (!selected_node_id.is_empty()) {
		_mutate_delete_dialogue_node(selected_node_id);
	}
}

void GoetheEditorWorkspace::_on_insp_speaker_selected(int p_idx) {
	if (updating_inspector_programmatically || selected_node_id.is_empty()) {
		return;
	}
	String meta = String(insp_speaker_option->get_item_metadata(p_idx));
	if (meta == "__custom__") {
		insp_speaker_custom_edit->set_visible(true);
		insp_speaker_custom_edit->grab_focus();
		return;
	}
	insp_speaker_custom_edit->set_visible(false);
	_mutate_node_speaker(selected_node_id, meta);
}

void GoetheEditorWorkspace::_on_insp_speaker_custom_submitted(const String &p_text) {
	if (!selected_node_id.is_empty()) {
		_mutate_node_speaker(selected_node_id, p_text.strip_edges());
	}
}

void GoetheEditorWorkspace::_on_insp_mood_preview_selected(int p_idx) {
	if (selected_node_id.is_empty()) {
		return;
	}
	Dictionary info = active_dialogue->get_node_info(selected_node_id);
	String speaker = String(info.get("speaker", String()));
	String mood = String(insp_mood_preview_option->get_item_metadata(p_idx));
	Ref<Texture2D> ptex = _load_portrait_texture(speaker, mood);
	if (ptex.is_valid()) {
		insp_portrait_preview->set_texture(ptex);
	}
}

void GoetheEditorWorkspace::_on_insp_line_apply(int p_line_idx, TextEdit *p_editor) {
	if (!p_editor || selected_node_id.is_empty()) {
		return;
	}
	_mutate_node_line_text(selected_node_id, p_line_idx, p_editor->get_text());
}

void GoetheEditorWorkspace::_on_insp_choice_text_submitted(const String &p_text, int p_choice_idx) {
	if (!selected_node_id.is_empty()) {
		_mutate_choice_field(selected_node_id, p_choice_idx, "text", p_text, true);
	}
}

void GoetheEditorWorkspace::_on_insp_choice_target_selected(int p_opt_idx, int p_choice_idx, OptionButton *p_opt) {
	if (updating_inspector_programmatically || !p_opt || selected_node_id.is_empty()) {
		return;
	}
	String to = String(p_opt->get_item_metadata(p_opt_idx));
	_mutate_choice_field(selected_node_id, p_choice_idx, "to", to, false);
}

// ============================================================================
// Live Dialogue Simulator (GoetheDialogueRunner)
// ============================================================================

void GoetheEditorWorkspace::_rebuild_sandbox_flags_from_yaml() {
	if (!is_inside_tree()) {
		return;
	}
	while (sim_flags_vb->get_child_count() > 0) {
		Node *c = sim_flags_vb->get_child(0);
		sim_flags_vb->remove_child(c);
		memdelete(c);
	}

	HashSet<String> found_flags;
	HashSet<String> found_items;

	// Collect existing keys in sandbox_ctx
	for (const KeyValue<String, bool> &E : sandbox_ctx->get_flags()) {
		found_flags.insert(E.key);
	}
	for (const KeyValue<String, bool> &E : sandbox_ctx->get_items()) {
		found_items.insert(E.key);
	}

	// Scan current YAML lines for `flag:` and `inventoryHas:` tokens
	PackedStringArray lines = yaml_editor->get_text().split("\n");
	for (int i = 0; i < lines.size(); i++) {
		String l = lines[i];
		int fpos = l.find("flag:");
		if (fpos >= 0) {
			String rest = l.substr(fpos + 5).strip_edges();
			int end = 0;
			while (end < rest.length() && rest[end] != ' ' && rest[end] != '}' && rest[end] != ',' && rest[end] != '#') {
				end++;
			}
			String key = _strip_yaml_scalar(rest.substr(0, end));
			if (!key.is_empty()) {
				found_flags.insert(key);
			}
		}
		int ipos = l.find("inventoryHas:");
		if (ipos >= 0) {
			String rest = l.substr(ipos + 13).strip_edges();
			int end = 0;
			while (end < rest.length() && rest[end] != ' ' && rest[end] != '}' && rest[end] != ',' && rest[end] != '#') {
				end++;
			}
			String key = _strip_yaml_scalar(rest.substr(0, end));
			if (!key.is_empty()) {
				found_items.insert(key);
			}
		}
	}

	for (const String &fk : found_flags) {
		CheckBox *cb = memnew(CheckBox);
		cb->set_text("flag: " + fk);
		cb->set_pressed_no_signal(sandbox_ctx->get_flag_state(fk));
		cb->connect(SceneStringName(toggled), callable_mp(this, &GoetheEditorWorkspace::_on_sim_flag_toggled).bind(fk, false));
		sim_flags_vb->add_child(cb);
	}
	for (const String &ik : found_items) {
		CheckBox *cb = memnew(CheckBox);
		cb->set_text("item: " + ik);
		cb->set_pressed_no_signal(sandbox_ctx->get_item_state(ik));
		cb->connect(SceneStringName(toggled), callable_mp(this, &GoetheEditorWorkspace::_on_sim_flag_toggled).bind(ik, true));
		sim_flags_vb->add_child(cb);
	}

	if (found_flags.is_empty() && found_items.is_empty()) {
		Label *hint = memnew(Label(TTR("No conditional flags referenced in this scene.")));
		sim_flags_vb->add_child(hint);
	}
}

void GoetheEditorWorkspace::_on_simulate_toolbar_pressed() {
	right_tabs->set_current_tab(1);
	_on_sim_start_pressed();
}

void GoetheEditorWorkspace::_on_sim_start_pressed() {
	if (current_is_manifest) {
		return;
	}
	Error err = active_dialogue->load_from_yaml(yaml_editor->get_text());
	if (err != OK) {
		_append_sim_log("[ERROR] " + active_dialogue->get_last_error());
		return;
	}
	sim_log_label->clear();
	_append_sim_log("[START] Dialogue '" + active_dialogue->get_id() + "'");

	err = sim_runner->start(active_dialogue);
	if (err != OK) {
		_append_sim_log("[ERROR] Failed to start GoetheDialogueRunner.");
		return;
	}
	sim_stop_btn->set_disabled(!sim_runner->is_active());
	sim_step_btn->set_disabled(!sim_runner->is_active() || sim_runner->is_waiting_choice());
}

void GoetheEditorWorkspace::_on_sim_step_pressed() {
	if (sim_runner.is_valid() && sim_runner->is_active() && !sim_runner->is_waiting_choice()) {
		sim_runner->advance();
		sim_step_btn->set_disabled(!sim_runner->is_active() || sim_runner->is_waiting_choice());
		sim_stop_btn->set_disabled(!sim_runner->is_active());
	}
}

void GoetheEditorWorkspace::_on_sim_stop_pressed() {
	if (sim_runner.is_valid() && sim_runner->is_active()) {
		sim_runner->abort("Stopped in editor");
	}
	active_sim_node_id.clear();
	sim_step_btn->set_disabled(true);
	sim_stop_btn->set_disabled(true);
	_rebuild_graph(false);
}

void GoetheEditorWorkspace::_on_sim_choice_pressed(const String &p_choice_id) {
	if (sim_runner.is_valid() && sim_runner->is_waiting_choice()) {
		_append_sim_log(String(U"[CHOICE] \u25B8 ") + p_choice_id);
		sim_runner->select_choice(p_choice_id);
		sim_step_btn->set_disabled(!sim_runner->is_active() || sim_runner->is_waiting_choice());
		sim_stop_btn->set_disabled(!sim_runner->is_active());
	}
}

void GoetheEditorWorkspace::_on_sim_flag_toggled(bool p_pressed, const String &p_key, bool p_is_inventory) {
	if (p_is_inventory) {
		sandbox_ctx->set_item_state(p_key, p_pressed);
	} else {
		sandbox_ctx->set_flag_state(p_key, p_pressed);
	}
}

void GoetheEditorWorkspace::_on_sim_add_custom_flag() {
	String k = sim_new_flag_edit->get_text().strip_edges();
	if (k.is_empty()) {
		return;
	}
	sandbox_ctx->set_flag_state(k, true);
	sim_new_flag_edit->clear();
	_rebuild_sandbox_flags_from_yaml();
}

void GoetheEditorWorkspace::_on_runner_node_presented(const Dictionary &p_node) {
	String nid = String(p_node.get("id", String()));
	String speaker = String(p_node.get("speaker", String()));
	String text = String(p_node.get("text", String()));
	Dictionary port = p_node.get("portrait", Dictionary());
	String port_id = String(port.get("id", speaker));
	String port_mood = String(port.get("mood", "neutral"));

	active_sim_node_id = nid;
	sim_speaker_label->set_text(_get_speaker_display_name(speaker));
	sim_speaker_label->add_theme_color_override(SceneStringName(font_color), _get_speaker_color(speaker).lightened(0.18f));
	sim_node_badge_label->set_text("node: " + nid + (port_mood.is_empty() ? String() : ("  |  mood: " + port_mood)));
	sim_dialogue_text->set_text(text);

	Ref<Texture2D> ptex = _load_portrait_texture(port_id, port_mood);
	sim_portrait_rect->set_texture(ptex.is_valid() ? ptex : get_editor_theme_icon(SNAME("Node")));

	// Clear old choices until choices_offered fires (or show Advance if linear)
	while (sim_choices_vb->get_child_count() > 0) {
		Node *c = sim_choices_vb->get_child(0);
		sim_choices_vb->remove_child(c);
		memdelete(c);
	}

	_append_sim_log("[NODE] " + nid + " (" + (speaker.is_empty() ? String("narrator") : speaker) + ")");
	_rebuild_graph(false);
}

void GoetheEditorWorkspace::_on_runner_choices_offered(const String &p_node_id, const Array &p_choices) {
	(void)p_node_id;
	while (sim_choices_vb->get_child_count() > 0) {
		Node *c = sim_choices_vb->get_child(0);
		sim_choices_vb->remove_child(c);
		memdelete(c);
	}
	for (int i = 0; i < p_choices.size(); i++) {
		if (p_choices[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary ch = p_choices[i];
		String cid = String(ch.get("id", String()));
		String ctxt = String(ch.get("text", cid));
		Button *btn = memnew(Button(String(U"\u25B8 ") + ctxt));
		btn->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		btn->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		btn->connect(SceneStringName(pressed), callable_mp(this, &GoetheEditorWorkspace::_on_sim_choice_pressed).bind(cid));
		sim_choices_vb->add_child(btn);
	}
	sim_step_btn->set_disabled(true);
}

void GoetheEditorWorkspace::_on_runner_effect_triggered(const Dictionary &p_effect) {
	String etype = String(p_effect.get("type", "EFFECT"));
	String etarget = String(p_effect.get("target", String()));
	_append_sim_log("[EFFECT] " + etype + (etarget.is_empty() ? String() : (" -> " + etarget)));
	_rebuild_sandbox_flags_from_yaml();
}

void GoetheEditorWorkspace::_on_runner_completed(const String &p_dlg_id) {
	active_sim_node_id = "$END";
	_append_sim_log("[END] Dialogue '" + p_dlg_id + "' completed.");
	while (sim_choices_vb->get_child_count() > 0) {
		Node *c = sim_choices_vb->get_child(0);
		sim_choices_vb->remove_child(c);
		memdelete(c);
	}
	sim_node_badge_label->set_text(TTR("Dialogue Completed ($END)"));
	sim_step_btn->set_disabled(true);
	sim_stop_btn->set_disabled(true);
	_rebuild_graph(false);
}

void GoetheEditorWorkspace::_on_runner_aborted(const String &p_dlg_id, const String &p_reason) {
	_append_sim_log("[ABORT] " + p_dlg_id + ": " + p_reason);
	active_sim_node_id.clear();
	sim_step_btn->set_disabled(true);
	sim_stop_btn->set_disabled(true);
}

void GoetheEditorWorkspace::_append_sim_log(const String &p_line) {
	sim_log_label->add_text(p_line + "\n");
}

#endif // TOOLS_ENABLED
