project('animalcrossing', ['c', 'cpp'],
    version: '1.0',
    default_options : [
        'buildtype=plain',
        'warning_level=0'
    ]
)

build_target = get_option('build_target')
libporpoise_default_options = []
if build_target != 'gc'
    # Native-width host structures consume more arena memory than their
    # 32-bit console counterparts. Select libPorpoise's generic extended
    # GameCube address profile for host builds only.
    libporpoise_default_options += ['host_memory_profile=gamecube_extended']
endif
libPorpoise_prj = subproject(
    'libPorpoise',
    default_options: libporpoise_default_options,
)


shared_args = [
    '-DF3DEX_GBI_2'
]

if(build_target == 'gc') 
shared_args += ['-DGAMECUBE']
endif

project_c_args = shared_args + [
    '-D_LANGUAGE_C'
]
project_cpp_args = shared_args + [
    '-D_LANGUAGE_C_PLUS_PLUS',
    '-fpermissive'
]

if build_target != 'gc'
    # GCC equivalents for CodeWarrior's C99 inline and tentative-definition
    # behavior.  These are host compiler semantics only; target code is
    # unchanged.
    project_c_args += [
        '-std=gnu99',
        '-fcommon',
        '-fgnu89-inline',
    ]
endif

add_project_arguments(project_c_args, language: 'c', native: build_target != 'gc')
add_project_arguments(project_cpp_args, language: 'cpp', native: build_target != 'gc')

# Decomp Toolkit
dtk_exe = find_program('dtk-tools/dtk', native: true)

# Extract GAFE01 assets
gafe_config_yml = meson.project_source_root() + '/config/GAFE01_00/config.yml'
gafe_dir = custom_target(
    command: ['scripts/run_in_dir.sh', meson.project_source_root(), dtk_exe, 'dol', 'split', gafe_config_yml, meson.current_build_dir() + '/@OUTPUT@' ] , output: 'GAFE01_00')

gafe_custom_assets = custom_target(
    input: gafe_dir,
    command: ['tools/process_custom_assets.py', '--source-root', meson.project_source_root()],
    output: 'custom_assets_done.txt',
    )

gafe_assets_dep = declare_dependency(
    sources: [gafe_dir, gafe_custom_assets]
)

animalcrossing_link_args = []

eppc_lcf = meson.project_source_root() / 'include' / 'eppc.lcf'

if(build_target == 'gc')
    animalcrossing_link_args += [
        '-lcf',
        eppc_lcf
    ]
endif

if(build_target == 'win64')
    # Static display lists contain canonical 32-bit address words.  Keep the
    # executable image at a verified low base and make that base fixed so
    # link-time pointer initializers remain representable without widening Gfx.
    animalcrossing_link_args += [
        '-Wl,--image-base,0x10000000',
        '-Wl,--disable-dynamicbase',
        '-Wl,--disable-high-entropy-va',
    ]
endif

if(get_option('address_sanitizer') == true)
    animalcrossing_link_args += [
        '-fsanitize=address'
    ]
endif

project_includes = include_directories('include', './GAFE01_00/include')
animalcrossing_libs = []


libporpoise_dep = dependency('libPorpoise')

subdir('src')

foresta_rel_lib = static_library('foresta.rel',
    include_directories: project_includes,
    pic: false,
    dependencies: [libporpoise_dep, gafe_assets_dep], 
    sources: [foresta_srcs],
    native: build_target != 'gc'
)
animalcrossing_libs += foresta_rel_lib

if build_target == 'win64'
    # GCC cannot directly emit a pointer-sized relocation into the u32 address
    # word of a C static display-list initializer.  Link the tagged COFF form,
    # then canonicalize every pair to the exact 2xu32 wire layout before the
    # executable is exposed as main.exe.
    animalcrossing_unfixed_exe = executable(
        'main.host-unfixed',
        dependencies: [ libporpoise_dep ],
        sources: [ boot_srcs ],
        link_args: [ animalcrossing_link_args ],
        link_with: [ animalcrossing_libs ],
        include_directories: [ project_includes ],
        native: true,
    )
    pe_static_u32_fixups = libPorpoise_prj.get_variable('pe_static_u32_fixups')
    animalcrossing_exe = custom_target(
        'main',
        input: animalcrossing_unfixed_exe,
        output: 'main.exe',
        command: [
            pe_static_u32_fixups,
            '--input', '@INPUT@',
            '--output', '@OUTPUT@',
            '--image-base', '0x10000000',
        ],
        build_by_default: true,
    )

    # libPorpoise owns the host runtime inventory; consumers only choose the
    # executable output directory.  App-local DLLs make the build runnable
    # without relying on PATH or unrelated machine-wide copies.
    libporpoise_runtime_files = libPorpoise_prj.get_variable(
        'libporpoise_win64_runtime_files',
    )
    libporpoise_runtime_basenames = libPorpoise_prj.get_variable(
        'libporpoise_win64_runtime_basenames',
    )
    assert(
        libporpoise_runtime_files.length() == libporpoise_runtime_basenames.length(),
        'libPorpoise Win64 runtime file/name lists must have equal length',
    )

    foreach runtime_index : range(libporpoise_runtime_files.length())
        configure_file(
            input: libporpoise_runtime_files[runtime_index],
            output: libporpoise_runtime_basenames[runtime_index],
            copy: true,
        )
    endforeach
else
    animalcrossing_exe = executable(
        'main',
        dependencies: [ libporpoise_dep ],
        sources: [ boot_srcs ],
        link_args: [ animalcrossing_link_args ],
        link_with: [ animalcrossing_libs ],
        include_directories: [ project_includes ],
        native: build_target != 'gc',
    )
endif

if build_target == 'win64'
    host_gbi_wire_fixture = executable(
        'host_gbi_wire_fixture',
        dependencies: [ libporpoise_dep ],
        sources: [ 'tests/host_gbi_wire_fixture.cpp' ],
        link_args: [ animalcrossing_link_args ],
        include_directories: [ project_includes ],
        native: true,
    )
    test('host-gbi-wire', host_gbi_wire_fixture)
endif

if build_target != 'gc'
    host_emu64_tmem_fixture = executable(
        'host_emu64_tmem_fixture',
        dependencies: [ libporpoise_dep ],
        sources: [ 'tests/host_emu64_tmem_fixture.cpp' ],
        include_directories: [ project_includes ],
        native: true,
    )
    test('host-emu64-tmem', host_emu64_tmem_fixture)
endif
