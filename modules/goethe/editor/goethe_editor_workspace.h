/**************************************************************************/
/*  goethe_editor_workspace.h                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             AETHERION ENGINE                           */
/*                     https://github.com/RogueFairyStudios               */
/**************************************************************************/

#pragma once

#ifdef TOOLS_ENABLED

#include "../goethe_dialogue.h"
#include "../goethe_dialogue_runner.h"
#include "../goethe_project.h"

#include "editor/docks/editor_dock.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/graph_edit.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/timer.h"
#include "scene/resources/syntax_highlighter.h"

class EditorFileDialog;

// Context object bound to GoetheDialogueRunner during in-editor simulation.
class GoetheSandboxContext : public Object {
	GDCLASS(GoetheSandboxContext, Object);

	HashMap<String, bool> flags_;
	HashMap<String, bool> inventory_;
	HashMap<String, String> vars_;

protected:
	static void _bind_methods();

public:
	void clear_all();
	void set_flag_state(const String &p_key, bool p_val);
	bool get_flag_state(const String &p_key) const;
	void set_item_state(const String &p_key, bool p_val);
	bool get_item_state(const String &p_key) const;

	const HashMap<String, bool> &get_flags() const { return flags_; }
	const HashMap<String, bool> &get_items() const { return inventory_; }

	// Hooks invoked by GoetheDialogueRunner
	bool goethe_has_flag(const String &p_key) const;
	void goethe_set_flag(const String &p_key, bool p_val);
	bool goethe_has_inventory_item(const String &p_id) const;
	String goethe_get_var(const String &p_key) const;
	void goethe_set_var(const String &p_key, const String &p_val);
};

class GoetheEditorWorkspace : public EditorDock {
	GDCLASS(GoetheEditorWorkspace, EditorDock);

public:
	enum ViewMode {
		VIEW_GRAPH_ONLY = 0,
		VIEW_SPLIT = 1,
		VIEW_YAML_ONLY = 2,
	};

private:
	struct SceneEntry {
		String id;
		String title;
		String chapter;
		String status;
		String res_path;
		bool is_manifest = false;
	};

	Ref<GoetheProject> project;
	Ref<GoetheDialogue> active_dialogue;
	Ref<GoetheDialogueRunner> sim_runner;
	GoetheSandboxContext *sandbox_ctx = nullptr;

	String loaded_gproj_path;
	String current_file_path;
	bool current_is_manifest = false;
	bool is_dirty = false;
	bool updating_yaml_programmatically = false;
	bool updating_inspector_programmatically = false;
	bool initial_scan_done = false;
	ViewMode view_mode = VIEW_GRAPH_ONLY;

	Vector<SceneEntry> scene_entries;
	Vector<int> filtered_scene_indices;
	HashMap<String, Vector2> saved_node_offsets;
	HashMap<String, StringName> node_id_to_graph_name;
	HashMap<StringName, String> graph_name_to_node_id;
	HashMap<String, Ref<Texture2D>> portrait_cache;

	String selected_node_id;
	String active_sim_node_id;

	// Top toolbar
	PanelContainer *top_bar_panel = nullptr;
	Label *project_badge_label = nullptr;
	Label *active_file_label = nullptr;
	Button *open_gproj_button = nullptr;
	Button *new_scene_button = nullptr;
	Button *open_yaml_button = nullptr;
	Button *save_button = nullptr;
	Button *reload_button = nullptr;

	Button *mode_graph_btn = nullptr;
	Button *mode_split_btn = nullptr;
	Button *mode_yaml_btn = nullptr;

	PanelContainer *validation_pill = nullptr;
	Label *validation_label = nullptr;
	Button *auto_layout_button = nullptr;
	Button *add_node_button = nullptr;
	Button *simulate_button = nullptr;

	// Error / validation detail banner
	PanelContainer *error_banner = nullptr;
	Label *error_banner_label = nullptr;

	// Left explorer (Scenes & Cast)
	TabContainer *left_tabs = nullptr;
	LineEdit *scene_filter_edit = nullptr;
	ItemList *scenes_list = nullptr;
	LineEdit *cast_filter_edit = nullptr;
	VBoxContainer *cast_cards_vb = nullptr;

	// Center workspace (GraphEdit + YAML CodeEdit)
	HSplitContainer *center_split = nullptr;
	PanelContainer *graph_panel = nullptr;
	GraphEdit *graph_edit = nullptr;
	PanelContainer *yaml_panel = nullptr;
	Label *yaml_header_label = nullptr;
	CodeEdit *yaml_editor = nullptr;
	Ref<CodeHighlighter> yaml_highlighter;
	Timer *yaml_debounce_timer = nullptr;

	// Right dock (Inspector & Live Simulator)
	TabContainer *right_tabs = nullptr;

	// Tab 0: Node Inspector
	Label *empty_inspector_label = nullptr;
	VBoxContainer *inspector_content_vb = nullptr;
	Label *insp_node_id_label = nullptr;
	Button *insp_set_start_btn = nullptr;
	Button *insp_jump_yaml_btn = nullptr;
	Button *insp_delete_node_btn = nullptr;

	TextureRect *insp_portrait_preview = nullptr;
	OptionButton *insp_speaker_option = nullptr;
	LineEdit *insp_speaker_custom_edit = nullptr;
	OptionButton *insp_mood_preview_option = nullptr;

	VBoxContainer *insp_lines_vb = nullptr;
	Button *insp_add_line_btn = nullptr;
	VBoxContainer *insp_choices_vb = nullptr;
	Button *insp_add_choice_btn = nullptr;

	// Tab 1: Live Simulator
	Button *sim_start_btn = nullptr;
	Button *sim_step_btn = nullptr;
	Button *sim_stop_btn = nullptr;
	PanelContainer *sim_stage_card = nullptr;
	TextureRect *sim_portrait_rect = nullptr;
	Label *sim_speaker_label = nullptr;
	Label *sim_node_badge_label = nullptr;
	RichTextLabel *sim_dialogue_text = nullptr;
	VBoxContainer *sim_choices_vb = nullptr;
	VBoxContainer *sim_flags_vb = nullptr;
	LineEdit *sim_new_flag_edit = nullptr;
	Button *sim_add_flag_btn = nullptr;
	RichTextLabel *sim_log_label = nullptr;

	// Dialogs
	EditorFileDialog *open_gproj_dialog = nullptr;
	EditorFileDialog *open_yaml_dialog = nullptr;
	EditorFileDialog *new_scene_dialog = nullptr;
	AcceptDialog *add_node_dialog = nullptr;
	LineEdit *add_node_id_edit = nullptr;
	OptionButton *add_node_speaker_opt = nullptr;
	LineEdit *add_node_line_edit = nullptr;

	void _apply_theme_styles();
	void _setup_yaml_highlighter();
	Ref<Texture2D> _load_portrait_texture(const String &p_character_id, const String &p_mood = String());
	Color _get_speaker_color(const String &p_speaker_id) const;
	String _get_speaker_display_name(const String &p_speaker_id) const;

	void _scan_workspace_for_goethe();
	void _scan_dir_recursive(const String &p_dir, String &r_first_gproj, Vector<String> &r_yaml_files) const;
	void _rebuild_scenes_list();
	void _rebuild_cast_cards();

	void _parse_and_refresh_from_buffer(bool p_preserve_layout = true);
	void _rebuild_graph(bool p_auto_layout_if_needed = true);
	void _compute_hierarchical_layout();
	void _update_validation_pill(const PackedStringArray &p_issues, const String &p_parse_error = String());
	void _rebuild_node_inspector();
	void _jump_yaml_to_node(const String &p_node_id);

	// Non-destructive surgical YAML helpers
	bool _find_node_line_range(const PackedStringArray &p_lines, const String &p_node_id, int &r_start_line, int &r_end_line, int &r_item_indent) const;
	void _apply_yaml_mutation(const String &p_new_yaml, bool p_reparse_immediately = true);
	void _mutate_set_start_node(const String &p_node_id);
	void _mutate_node_speaker(const String &p_node_id, const String &p_speaker);
	void _mutate_node_line_text(const String &p_node_id, int p_line_idx, const String &p_new_text);
	void _mutate_add_node_line(const String &p_node_id);
	void _mutate_choice_field(const String &p_node_id, int p_choice_idx, const String &p_field_key, const String &p_new_value, bool p_quote_value);
	void _mutate_add_choice(const String &p_node_id);
	void _mutate_add_dialogue_node(const String &p_node_id, const String &p_speaker, const String &p_initial_line);
	void _mutate_delete_dialogue_node(const String &p_node_id);

	// UI callbacks
	void _on_view_mode_selected(int p_mode);
	void _on_open_gproj_pressed();
	void _on_gproj_file_selected(const String &p_path);
	void _on_open_yaml_pressed();
	void _on_yaml_file_selected(const String &p_path);
	void _on_new_scene_pressed();
	void _on_new_scene_file_selected(const String &p_path);
	void _on_save_pressed();
	void _on_reload_pressed();
	void _on_scene_filter_changed(const String &p_text);
	void _on_scene_selected(int p_idx);
	void _on_cast_filter_changed(const String &p_text);

	void _on_yaml_text_changed();
	void _on_yaml_debounce_timeout();

	void _on_graph_node_selected(Node *p_node);
	void _on_graph_connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _on_graph_disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _on_graph_node_dragged(const Vector2 &p_from, const Vector2 &p_to, const String &p_node_id);
	void _on_auto_layout_pressed();
	void _on_add_node_pressed();
	void _on_add_node_confirmed();

	// Inspector callbacks
	void _on_insp_set_start_pressed();
	void _on_insp_jump_yaml_pressed();
	void _on_insp_delete_node_pressed();
	void _on_insp_speaker_selected(int p_idx);
	void _on_insp_speaker_custom_submitted(const String &p_text);
	void _on_insp_mood_preview_selected(int p_idx);
	void _on_insp_line_apply(int p_line_idx, TextEdit *p_editor);
	void _on_insp_choice_text_submitted(const String &p_text, int p_choice_idx);
	void _on_insp_choice_target_selected(int p_opt_idx, int p_choice_idx, OptionButton *p_opt);

	// Live Simulator callbacks
	void _rebuild_sandbox_flags_from_yaml();
	void _on_simulate_toolbar_pressed();
	void _on_sim_start_pressed();
	void _on_sim_step_pressed();
	void _on_sim_stop_pressed();
	void _on_sim_choice_pressed(const String &p_choice_id);
	void _on_sim_flag_toggled(bool p_pressed, const String &p_key, bool p_is_inventory);
	void _on_sim_add_custom_flag();
	void _on_runner_node_presented(const Dictionary &p_node);
	void _on_runner_choices_offered(const String &p_node_id, const Array &p_choices);
	void _on_runner_effect_triggered(const Dictionary &p_effect);
	void _on_runner_completed(const String &p_dlg_id);
	void _on_runner_aborted(const String &p_dlg_id, const String &p_reason);
	void _append_sim_log(const String &p_line);

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;
	static void _bind_methods();

public:
	static bool looks_like_goethe_file(const String &p_path);

	bool open_project_manifest(const String &p_path, bool p_open_first_scene = true);
	bool open_dialogue_file(const String &p_path);
	bool save_current_file();
	bool has_unsaved_changes() const { return is_dirty; }
	String get_current_file_path() const { return current_file_path; }

	GoetheEditorWorkspace();
	~GoetheEditorWorkspace() override;
};

#endif // TOOLS_ENABLED
