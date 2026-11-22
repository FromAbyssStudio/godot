/**************************************************************************/
/*  goethe_editor_plugin.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             AETHERION ENGINE                           */
/*                     https://github.com/RogueFairyStudios               */
/**************************************************************************/

#include "goethe_editor_plugin.h"

#ifdef TOOLS_ENABLED

#include "core/object/callable_mp.h"
#include "core/string/translation_server.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"

GoetheFileSystemContextPlugin::GoetheFileSystemContextPlugin(const Callable &p_open_callback) :
		open_callback_(p_open_callback) {
}

void GoetheFileSystemContextPlugin::get_options(const OptionsData &p_data) {
	if (!p_data.has("paths")) {
		return;
	}
	PackedStringArray paths = p_data["paths"];
	if (paths.size() != 1) {
		return;
	}
	String p = paths[0];
	String lower = p.to_lower();
	if (lower.ends_with(".yaml") || lower.ends_with(".yml")) {
		Ref<Texture2D> icon;
		if (EditorNode::get_singleton() && EditorNode::get_singleton()->get_editor_theme().is_valid()) {
			icon = EditorNode::get_singleton()->get_editor_theme()->get_icon(SNAME("ScriptExtend"), EditorStringName(EditorIcons));
		}
		add_context_menu_item(TTR("Open in Goethe Workspace"), callable_mp(this, &GoetheFileSystemContextPlugin::_on_open_selected), icon);
	}
}

void GoetheFileSystemContextPlugin::_on_open_selected(const Variant &p_context) {
	if (!open_callback_.is_valid()) {
		return;
	}
	if (p_context.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_context;
		PackedStringArray paths = d.get("paths", PackedStringArray());
		if (!paths.is_empty()) {
			open_callback_.call(paths[0]);
		}
	} else if (p_context.get_type() == Variant::PACKED_STRING_ARRAY) {
		PackedStringArray paths = p_context;
		if (!paths.is_empty()) {
			open_callback_.call(paths[0]);
		}
	}
}

GoetheEditorPlugin::GoetheEditorPlugin() {
	singleton = this;

	workspace = memnew(GoetheEditorWorkspace);
	workspace->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	EditorDockManager::get_singleton()->add_dock(workspace);
	workspace->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	workspace->hide();
}

GoetheEditorPlugin::~GoetheEditorPlugin() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void GoetheEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_tool_menu_item(TTR("Open Goethe Dialogue Workspace"), callable_mp(this, &GoetheEditorPlugin::_open_workspace_from_menu));
			fs_context_plugin.instantiate(callable_mp(this, &GoetheEditorPlugin::_open_path_in_workspace));
			add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, fs_context_plugin);
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_tool_menu_item(TTR("Open Goethe Dialogue Workspace"));
			if (fs_context_plugin.is_valid()) {
				remove_context_menu_plugin(fs_context_plugin);
				fs_context_plugin.unref();
			}
		} break;
	}
}

void GoetheEditorPlugin::_open_workspace_from_menu() {
	if (workspace) {
		workspace->open();
		workspace->make_visible();
	}
}

void GoetheEditorPlugin::_open_path_in_workspace(const String &p_path) {
	if (!workspace || p_path.is_empty()) {
		return;
	}
	if (p_path.to_lower().ends_with(".gproj.yaml") || p_path.to_lower().ends_with(".gproj.yml")) {
		workspace->open_project_manifest(p_path, false);
	} else {
		workspace->open_dialogue_file(p_path);
	}
	workspace->open();
	workspace->make_visible();
}

bool GoetheEditorPlugin::try_open_goethe_file(const String &p_path) {
	if (!workspace || !GoetheEditorWorkspace::looks_like_goethe_file(p_path)) {
		return false;
	}
	_open_path_in_workspace(p_path);
	return true;
}

void GoetheEditorPlugin::make_visible(bool p_visible) {
	if (!workspace) {
		return;
	}
	if (p_visible) {
		workspace->show();
	} else {
		workspace->hide();
	}
}

void GoetheEditorPlugin::save_external_data() {
	if (workspace && workspace->has_unsaved_changes()) {
		workspace->save_current_file();
	}
}

String GoetheEditorPlugin::get_unsaved_status(const String &p_for_scene) const {
	if (!p_for_scene.is_empty() || !workspace || !workspace->has_unsaved_changes()) {
		return String();
	}
	return vformat(TTR("Save changes to Goethe dialogue '%s' before closing?"), workspace->get_current_file_path().get_file());
}

#endif // TOOLS_ENABLED
