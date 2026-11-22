/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/

#include "register_types.h"

#include "goethe_api.h"
#include "goethe_dialogue.h"
#include "goethe_dialogue_runner.h"
#include "goethe_locale_manager.h"
#include "goethe_project.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/goethe_editor_plugin.h"
#include "editor/goethe_editor_workspace.h"
#endif

void initialize_goethe_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(GoetheDialogue);
		GDREGISTER_CLASS(GoetheDialogueRunner);
		GDREGISTER_CLASS(GoetheProject);
		GDREGISTER_CLASS(GoetheLocaleManager);
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(GoetheSandboxContext);
		GDREGISTER_INTERNAL_CLASS(GoetheEditorWorkspace);
		GDREGISTER_INTERNAL_CLASS(GoetheFileSystemContextPlugin);
		GDREGISTER_INTERNAL_CLASS(GoetheEditorPlugin);
		EditorPlugins::add_by_type<GoetheEditorPlugin>();
	}
#endif
}

void uninitialize_goethe_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	GoetheApi::shutdown();
}
