qiec_module(QtIec104
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104client.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104connectionparameters.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104server.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104serversession.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104connection.h
    qiec104connection.cpp
    qiec104client.cpp
    qiec104server.cpp
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104redundancygroup.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104redundantclient.h
    qiec104redundancygroup.cpp
    qiec104redundantclient.cpp
    qiec104apdu_p.h
    qiec104apdu.cpp
    qiec104apci_p.h
    qiec104apci.cpp
)
target_link_libraries(QtIec104 PUBLIC QtIec60870Core Qt6::Network)

if(Qt6_VERSION VERSION_GREATER_EQUAL 6.4 AND NOT QT_FEATURE_ssl STREQUAL "OFF")
    option(QIEC60870_WITH_TLS "Enable IEC 104 TLS using Qt Network" ON)
    if(QIEC60870_WITH_TLS)
        set(QIEC104_HAS_TLS ON PARENT_SCOPE)
        target_compile_definitions(QtIec104 PUBLIC QIEC104_HAS_TLS=1)
    endif()
endif()
