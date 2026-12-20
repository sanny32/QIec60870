qiec_module(QtIec101
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101master.h
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101parameters.h
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101slave.h
    qiec101linklayer_p.h
)
target_link_libraries(QtIec101 PUBLIC QtIec60870Core Qt6::SerialPort)
