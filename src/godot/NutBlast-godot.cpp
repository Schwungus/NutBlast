#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

#include <gdextension_interface.h>

#include <NutBlast.h>

#include "NutBlast-godot.hpp"

namespace {
    void nb_logger(NutBlast_LogLevel level, const char* line) {
        switch (level) {
        case NB_LogError:
            godot::print_error(line);
            break;
        default:
            godot::print_line(line);
            break;
        }
    }
} // namespace

NutBlastSingleton::NutBlastSingleton() {
    NutBlast_SetLogger(nb_logger);
    NutBlast_SetLogLevel(NB_LogInfo);
}

NutBlastSingleton::~NutBlastSingleton() {
    NutBlast_Cleanup();
}

void NutBlastSingleton::init(const godot::String& game_id, int max_channels) {
    NutBlast_Init({
        .game_id = game_id.ascii().get_data(),
        .max_channels = static_cast<NutBlast_ChannelID>(max_channels),
    });
}

void NutBlastPeer::_bind_methods() {
    using namespace godot;

    // ClassDB::bind_method(D_METHOD("print_type", "variant"), &NutBlastPeer::print_type);
}

void NutBlastSingleton::_bind_methods() {
    using namespace godot;

    ClassDB::bind_method(D_METHOD("init", "string", "number"), &NutBlastSingleton::init);
}

namespace {
    NutBlastSingleton* singleton = nullptr;

    void initialize_peer(godot::ModuleInitializationLevel p_level) {
        using namespace godot;

        if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE)
            ClassDB::register_class<NutBlastPeer>();
    }

    void terminate_peer(godot::ModuleInitializationLevel p_level) {
        using namespace godot;

        if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        }
    }

    void initialize_singleton(godot::ModuleInitializationLevel p_level) {
        using namespace godot;

        if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
            ClassDB::register_class<NutBlastSingleton>();
            singleton = memnew(NutBlastSingleton);
            Engine::get_singleton()->register_singleton("NutBlast", singleton);
        }
    }

    void terminate_singleton(godot::ModuleInitializationLevel p_level) {
        using namespace godot;

        if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
            Engine::get_singleton()->unregister_singleton("NutBlast");
            memdelete(singleton);
            singleton = nullptr;
        }
    }
} // namespace

extern "C" GDExtensionBool GDE_EXPORT NutBlast_godot_init(GDExtensionInterfaceGetProcAddress p_get_proc_address,
    GDExtensionClassLibraryPtr p_library, GDExtensionInitialization* r_initialization) {
    using namespace godot;

    GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);

    init_obj.register_initializer(initialize_peer);
    init_obj.register_terminator(terminate_peer);

    init_obj.register_initializer(initialize_singleton);
    init_obj.register_terminator(terminate_singleton);

    init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);

    return init_obj.init();
}
