qiec_module(QtIec104
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104client.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104connectionparameters.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104server.h
    ${PROJECT_SOURCE_DIR}/include/QtIec104/qiec104serversession.h
    qiec104apci_p.h
)
target_link_libraries(QtIec104 PUBLIC QtIec60870Core Qt6::Network)
