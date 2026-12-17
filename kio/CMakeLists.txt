add_definitions(-DTRANSLATION_DOMAIN="kdeconnect-kio")

kcoreaddons_add_plugin(kio_kdeconnect SOURCES kiokdeconnect.cpp INSTALL_NAMESPACE "kf6/kio")

set_target_properties(kio_kdeconnect PROPERTIES OUTPUT_NAME "kdeconnect")
kdeconnect_add_plugin_logging(kio_kdeconnect kio)

target_link_libraries(kio_kdeconnect
    kdeconnectdbusinterfaces
    kdeconnectmodels
    Qt::Core
    Qt::Network
    KF6::KIOCore
    KF6::I18n
    Sonic::Logging
)

install(FILES kdeconnect-network.desktop  DESTINATION ${KDE_INSTALL_DATADIR}/remoteview)
install(FILES solid_kdeconnect.desktop DESTINATION ${KDE_INSTALL_DATADIR}/solid/actions)
