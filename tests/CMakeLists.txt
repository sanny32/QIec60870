add_executable(tst_qiec60870 tst_qiec60870.cpp)
foreach(module IN ITEMS QtIec101 QtIec104)
    if(TARGET ${module})
        target_link_libraries(tst_qiec60870 PRIVATE ${module})
        target_compile_definitions(tst_qiec60870 PRIVATE HAVE_${module})
    endif()
endforeach()
target_link_libraries(tst_qiec60870 PRIVATE QtIec60870Core)
add_test(NAME qiec60870 COMMAND tst_qiec60870)

add_executable(tst_asducodec tst_asducodec.cpp)
target_link_libraries(tst_asducodec PRIVATE QtIec60870Core)
add_test(NAME asducodec COMMAND tst_asducodec)

add_executable(tst_filetransfer tst_filetransfer.cpp)
target_link_libraries(tst_filetransfer PRIVATE QtIec60870Core)
add_test(NAME filetransfer COMMAND tst_filetransfer)

add_executable(tst_application tst_application.cpp)
target_link_libraries(tst_application PRIVATE QtIec60870Core)
add_test(NAME application COMMAND tst_application)

add_executable(tst_procedures tst_procedures.cpp)
target_link_libraries(tst_procedures PRIVATE QtIec60870Core)
add_test(NAME procedures COMMAND tst_procedures)

add_executable(tst_systemservices tst_systemservices.cpp)
target_link_libraries(tst_systemservices PRIVATE QtIec60870Core)
add_test(NAME systemservices COMMAND tst_systemservices)

add_executable(tst_filesession tst_filesession.cpp)
target_link_libraries(tst_filesession PRIVATE QtIec60870Core)
add_test(NAME filesession COMMAND tst_filesession)
