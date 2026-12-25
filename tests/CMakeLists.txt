# Headless tests: run with Qt's offscreen platform.
foreach(api 2 3 4)
    gtkqt_add_program(test-api${api} ${CMAKE_CURRENT_SOURCE_DIR}/test-api.c ${api})
    add_test(NAME api${api} COMMAND test-api${api})
    set_tests_properties(api${api} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# GTK 2 era API (item factories, buffer signals, border windows, GCs, printing)
gtkqt_add_program(test-gtk2 ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk2.c 2)
add_test(NAME gtk2 COMMAND test-gtk2)
set_tests_properties(gtk2 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# GTK 4 API (clipboard, drag sources, list views)
gtkqt_add_program(test-gtk4 ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk4.c 4)
add_test(NAME gtk4 COMMAND test-gtk4)
set_tests_properties(gtk4 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# GTK 1.2 API (type system, custom widgets, CList, XPM, fonts)
gtkqt_add_program(test-gtk1 ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk1.c 1)
# GTK 1 code must compile with the errors GCC 14 and clang 16 turned on
# (the C mode stays gnu17: C23 has no unprototyped functions, which GTK 1 used)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test-gtk1 PRIVATE -std=gnu17 -Werror=incompatible-pointer-types -Werror=int-conversion
        -Werror=implicit-function-declaration -Werror=implicit-int)
endif()
add_test(NAME gtk1 COMMAND test-gtk1)
set_tests_properties(gtk1 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Programs with plugins use the shared library: one toolkit for all modules
if(GTKQT_BUILD_SHARED)
    add_executable(test-plugin ${CMAKE_CURRENT_SOURCE_DIR}/test-plugin.c)
    target_compile_definitions(test-plugin PRIVATE GTKQT_API_VERSION=2)
    target_link_libraries(test-plugin PRIVATE gtk-made-qt-shared)
    add_library(test-plugin-module MODULE ${CMAKE_CURRENT_SOURCE_DIR}/test-plugin-module.c)
    target_compile_definitions(test-plugin-module PRIVATE GTKQT_API_VERSION=2)
    target_include_directories(test-plugin-module PRIVATE ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(test-plugin-module PRIVATE gtk-made-qt-shared)
    add_test(NAME plugin COMMAND test-plugin $<TARGET_FILE:test-plugin-module>)
    set_tests_properties(plugin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Xlib next to GDK (libgtkqt-x11.a)
gtkqt_add_program(test-x11 ${CMAKE_CURRENT_SOURCE_DIR}/test-x11.c 2)
target_link_libraries(test-x11 PRIVATE gtkqt-x11)
add_test(NAME x11 COMMAND test-x11)
set_tests_properties(x11 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# A Glade 2 era program (Asunder): worker threads under the GDK lock,
# entry completion, file chooser button, label widgets
gtkqt_add_program(test-asunder ${CMAKE_CURRENT_SOURCE_DIR}/test-asunder.c 2)
add_test(NAME asunder COMMAND test-asunder)
set_tests_properties(asunder PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# A GtkBuilder program of the GTK 2 era (Galculator): builder accelerators,
# toggle button click order, radio menu groups, keysyms, tag tables ...
gtkqt_add_program(test-galculator ${CMAKE_CURRENT_SOURCE_DIR}/test-galculator.c 2)
target_link_options(test-galculator PRIVATE -rdynamic)   # gtk_builder_connect_signals finds the handlers
add_test(NAME galculator COMMAND test-galculator)
set_tests_properties(galculator PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# A GTK 2 mail client (Sylpheed): tree view columns and row events, select
# functions, row references, text tags, images and child anchors, key
# bindings, the accel map, text combo models, menu item labels ...
gtkqt_add_program(test-sylpheed ${CMAKE_CURRENT_SOURCE_DIR}/test-sylpheed.c 2)
add_test(NAME sylpheed COMMAND test-sylpheed)
set_tests_properties(sylpheed PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# GdkPixbuf's loader, animations, formats; GtkImage playing an animation
gtkqt_add_program(test-pixbuf ${CMAKE_CURRENT_SOURCE_DIR}/test-pixbuf.c 2)
add_test(NAME pixbuf COMMAND test-pixbuf)
set_tests_properties(pixbuf PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# Xournal on libgnomecanvas: GtkLayout's bin_window, a scrolled window's
# shared adjustments and scroll bars, a text view sized to its text,
# pixbufs on caller memory, the clipboard with program-provided targets ...
gtkqt_add_program(test-xournal ${CMAKE_CURRENT_SOURCE_DIR}/test-xournal.c 2)
add_test(NAME xournal COMMAND test-xournal)
set_tests_properties(xournal PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# gtkrc: user rc file, styles by class / widget / widget_class, the key
# theme, the program's own rc bindings, program colours over rc colours
gtkqt_add_program(test-rc ${CMAKE_CURRENT_SOURCE_DIR}/test-rc.c 2)
add_test(NAME rc COMMAND test-rc)
set_tests_properties(rc PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# CSS: colours and fonts by node / type / #name / .class, states,
# priorities, per-widget providers, @binding-set, the key theme
gtkqt_add_program(test-css ${CMAKE_CURRENT_SOURCE_DIR}/test-css.c 3)
add_test(NAME css COMMAND test-css)
set_tests_properties(css PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# tree models through the interface: sorting stores, filter and sort
# models, chains in a view, a program's own model, row references
gtkqt_add_program(test-treemodel ${CMAKE_CURRENT_SOURCE_DIR}/test-treemodel.c 3)
add_test(NAME treemodel COMMAND test-treemodel)
set_tests_properties(treemodel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# GTK 3 odds and ends (Transmission): icon theme, tooltips, type-ahead,
# combo separators, file chooser buttons, actions on tool items
gtkqt_add_program(test-gtk3misc ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk3misc.c 3)
add_test(NAME gtk3misc COMMAND test-gtk3misc)
gtkqt_add_program(test-gtk3text ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk3text.c 3)
add_test(NAME gtk3text COMMAND test-gtk3text)
set_tests_properties(gtk3text PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
set_tests_properties(gtk3misc PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
gtkqt_add_program(test-gtk3menu ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk3menu.c 3)
add_test(NAME gtk3menu COMMAND test-gtk3menu)
set_tests_properties(gtk3menu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# PyGObject over our typelibs (GIMP's Python plug-ins): only where a
# Python with the gi module is found
if(GTKQT_BUILD_SHARED AND TARGET gtkqt-typelibs)
    set(gtkqt_pygi "")
    foreach(py python3 python3.13 python3.12 python3.11 python3.10)
        find_program(gtkqt_py_${py} ${py})
        if(gtkqt_py_${py} AND NOT gtkqt_pygi)
            execute_process(COMMAND ${gtkqt_py_${py}} -c "import gi" RESULT_VARIABLE r OUTPUT_QUIET ERROR_QUIET)
            if(r EQUAL 0)
                set(gtkqt_pygi ${gtkqt_py_${py}})
            endif()
        endif()
    endforeach()
    if(gtkqt_pygi)
        add_test(NAME pygobject COMMAND ${gtkqt_pygi} ${CMAKE_CURRENT_SOURCE_DIR}/test-pygobject.py)
        set_tests_properties(pygobject PROPERTIES TIMEOUT 60 ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;GI_TYPELIB_PATH=${CMAKE_BINARY_DIR}/girepository-1.0;LD_LIBRARY_PATH=$<TARGET_FILE_DIR:gtk-made-qt-shared>")
    endif()
endif()

# vfunc signatures as GTK 3 has them (GCC 14+ makes a mismatch an error)
gtkqt_add_program(test-vfuncs ${CMAKE_CURRENT_SOURCE_DIR}/test-vfuncs.c 3)
target_compile_options(test-vfuncs PRIVATE -Werror=incompatible-pointer-types)
add_test(NAME vfuncs COMMAND test-vfuncs)

# GtkAction, GtkActionGroup and GtkUIManager as GIMP 2.10 uses them: class
# structures subclassed, merges into placeholders and their removal, smart
# separators, empty menus hidden, accelerators from the accel map
gtkqt_add_program(test-gtk2actions ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk2actions.c 2)
add_test(NAME gtk2actions COMMAND test-gtk2actions)
set_tests_properties(gtk2actions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# GTK 2 class hooks programs fill in: a container class's own child
# properties and child-notify, the modifier style (GtkRcStyle), scale button
# value_changed, show_all through the class, option menu fields, link hook
gtkqt_add_program(test-gtk2classes ${CMAKE_CURRENT_SOURCE_DIR}/test-gtk2classes.c 2)
add_test(NAME gtk2classes COMMAND test-gtk2classes)
set_tests_properties(gtk2classes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
