if(NOT KIRIN_HYPHA_U07Q)
    target_sources(${TARGET} PRIVATE
        src/signal/ProductEndpoint.cpp src/signal/ProductController.cpp src/signal/HostBuffer.cpp
        src/signal/ProductAdmissionDiag.cpp src/signal/ProductControllerPlan.cpp)
    if(APPLE)
        target_link_libraries(${TARGET} PRIVATE "-framework CoreAudio")
    endif()
    if("${TARGET}" STREQUAL "KirinHyphaPOST")
        target_sources(${TARGET} PRIVATE src/signal/ProductRegistry.cpp src/signal/LeakWitness.cpp)
    endif()
endif()
