# SPDX-FileCopyrightText: 2015 Aleix Pol Gonzalez <aleixpol@kde.org>
# Redistribution and use is allowed according to the terms of the BSD license.

# Declare the Sonic Logging component org.sonicde.connect.<component> for a plugin; the plugin links Sonic::Logging itself
function(kdeconnect_add_plugin_logging target component)
    target_sources(${target} PRIVATE ${PROJECT_SOURCE_DIR}/sonic_logging_plugin.cpp)
    target_compile_definitions(${target} PRIVATE SONIC_LOGGING_COMPONENT_ID="org.sonicde.connect.${component}")
endfunction()

# Function to create the plugin and its logging component
function(kdeconnect_add_plugin plugin_name)
    kcoreaddons_add_plugin(${plugin_name} ${ARGN} INSTALL_NAMESPACE kdeconnect)

    string(REPLACE "kdeconnect_" "" component "${plugin_name}")
    kdeconnect_add_plugin_logging(${plugin_name} ${component})
    target_link_libraries(${plugin_name} Sonic::Logging)
endfunction()

