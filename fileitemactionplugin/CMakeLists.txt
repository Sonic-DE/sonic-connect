add_definitions(-DTRANSLATION_DOMAIN="kdeconnect-fileitemaction")

add_library(kdeconnectfileitemaction MODULE sendfileitemaction.cpp deviceactionjob.cpp)

kdeconnect_add_plugin_logging(kdeconnectfileitemaction fileitemaction)
target_link_libraries(
    kdeconnectfileitemaction
    KF6::KIOWidgets
    KF6::I18n
    Sonic::Logging
    kdeconnectdbusinterfaces
    kdeconnectmodels
    kdeconnectcore
)
install(TARGETS kdeconnectfileitemaction DESTINATION ${KDE_INSTALL_PLUGINDIR}/kf6/kfileitemaction)
