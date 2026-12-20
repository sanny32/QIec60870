qiec_module(QtIec104
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104client.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104connectionparameters.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104server.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104serversession.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104connection.h
    qiec104connection.cpp
    qiec104client.cpp
    qiec104server.cpp
    qiec104apdu_p.h
    qiec104apdu.cpp
    qiec104apci_p.h
    qiec104apci.cpp
)
target_link_libraries(QtIec104 PUBLIC QtIec60870Core Qt6::Network)
