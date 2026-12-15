# FlexCat is a host tool because its catalogs are shared by AROS and MorphOS.
find_program(AOS_FLEXCAT flexcat DOC "Host FlexCat catalog compiler")
if(NOT AOS_FLEXCAT)
    include(ExternalProject)
    find_program(AOS_HOST_MAKE NAMES gmake make REQUIRED)
    ExternalProject_Add(aos-flexcat
        URL https://codeload.github.com/adtools/flexcat/tar.gz/38ad07cf0d2bb789826a929f4e6f7d26556414ff
        URL_HASH SHA256=079df35c47ab770f9a85992cd1f2bb197882ab6e4a51d232db4b746a239246ab
        CONFIGURE_COMMAND ${AOS_HOST_MAKE} -C <SOURCE_DIR>/src OS=unix bootstrap
        BUILD_COMMAND ${AOS_HOST_MAKE} -C <SOURCE_DIR>/src OS=unix DEBUG=
        BUILD_BYPRODUCTS <SOURCE_DIR>/src/bin_unix/flexcat
        INSTALL_COMMAND "")
    ExternalProject_Get_Property(aos-flexcat SOURCE_DIR)
    set(AOS_FLEXCAT ${SOURCE_DIR}/src/bin_unix/flexcat)
endif()

set(description ${CMAKE_CURRENT_SOURCE_DIR}/aos-phone.cd)
set(template ${CMAKE_CURRENT_SOURCE_DIR}/messages.sd)
set(messages ${CMAKE_CURRENT_BINARY_DIR}/aos-phone-messages.inc)
add_custom_command(OUTPUT ${messages}
    COMMAND ${AOS_FLEXCAT} ${description} "${messages}=${template}"
    DEPENDS ${AOS_FLEXCAT} ${description} ${template}
    VERBATIM)

file(GLOB translations CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.ct")
foreach(translation IN LISTS translations)
    get_filename_component(language ${translation} NAME_WE)
    set(destination ${PROJECT_BINARY_DIR}/Catalogs/${language})
    set(catalog ${destination}/aos-phone.catalog)
    add_custom_command(OUTPUT ${catalog}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${destination}
        COMMAND ${AOS_FLEXCAT} ${description} ${translation} "CATALOG=${catalog}"
        DEPENDS ${AOS_FLEXCAT} ${description} ${translation}
        COMMENT "Building ${language} aos-phone.catalog"
        VERBATIM)
    list(APPEND catalogs ${catalog})
endforeach()

add_custom_target(aos-phone-catalogs DEPENDS ${messages} ${catalogs})
add_dependencies(aos-phone aos-phone-catalogs)
target_include_directories(aos-phone PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
