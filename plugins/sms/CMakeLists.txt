kdeconnect_add_plugin(kdeconnect_sms SOURCES ${kdeconnect_sms_SRCS})

target_sources(kdeconnect_sms PRIVATE
    smsplugin.cpp
    conversationsdbusinterface.cpp
    requestconversationworker.cpp
)

target_link_libraries(kdeconnect_sms
    kdeconnectcore
    kdeconnectmodels
    kdeconnectdbusinterfaces
    Qt::DBus
    KF6::I18n
    KF6::Notifications
    KF6::ColorScheme
    Qt::Widgets
)
