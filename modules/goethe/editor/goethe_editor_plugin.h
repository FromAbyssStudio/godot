/**************************************************************************/
/*  goethe_editor_plugin.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             AETHERION ENGINE                           */
/*                     https://github.com/RogueFairyStudios               */
/**************************************************************************/

#pragma once

#ifdef TOOLS_ENABLED

#include "goethe_editor_workspace.h"

#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/plugins/editor_plugin.h"

class GoetheFileSystemContextPlugin : public EditorContextMenuPlugin {
	GDCLASS(GoetheFileSystemContextPlugin, EditorContextMenuPlugin);

	Callable open_callback_;

	void _on_open_selected(const Variant &p_context);

public:
	virtual void get_options(const OptionsData &p_data) override;

	explicit GoetheFileSystemContextPlugin(const Callable &p_open_callback = Callable());
};

class GoetheEditorPlugin : public EditorPlugin {
	GDCLASS(GoetheEditorPlugin, EditorPlugin);

	static inline GoetheEditorPlugin *singleton = nullptr;

	GoetheEditorWorkspace *workspace = nullptr;
	Ref<GoetheFileSystemContextPlugin> fs_context_plugin;

	void _open_workspace_from_menu();
	void _open_path_in_workspace(const String &p_path);

protected:
	void _notification(int p_what);

public:
	static GoetheEditorPlugin *get_singleton() { return singleton; }

	virtual String get_plugin_name() const override { return "Goethe"; }
	virtual void make_visible(bool p_visible) override;
	virtual void save_external_data() override;
	virtual String get_unsaved_status(const String &p_for_scene = "") const override;

	bool try_open_goethe_file(const String &p_path);
	GoetheEditorWorkspace *get_workspace() const { return workspace; }

	GoetheEditorPlugin();
	~GoetheEditorPlugin() override;
};

#endif // TOOLS_ENABLED
