qiec_module(QtIec101
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101master.h
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101parameters.h
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101slave.h
    ${PROJECT_SOURCE_DIR}/include/QtIec101/qiec101port.h
    qiec101port.cpp
    qiec101frame_p.h
    qiec101frame.cpp
    qiec101linklayer_p.h
    qiec101linklayer.cpp
)
target_link_libraries(QtIec101 PUBLIC QtIec60870Core Qt6::SerialPort)
