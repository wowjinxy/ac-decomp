subdir('game')
subdir('static')
subdir('system')

foresta_srcs = files(
    'audio.c',
    'c_keyframe.c',
    'ev_cherry_manager.c',
    'evw_anime.c',
    #'executor.c' TODO
    'f_furniture.c',
    'famicom_emu.c',
    'first_game.c',
    'game.c',
    'gamealloc.c',
    'gfxalloc.c',
    'graph.c',
    'irqmgr.c',
    'lb_reki.c',
    'lb_rtc.c',
    'main.c',
    'padmgr.c',
    'player_select.c',
    'PreRender.c',
    's_cpak.c',
    'save_menu.c',
    'second_game.c',
    'THA_GA.c',
    'TwoHeadArena.c',
    'zurumode.c'
)

# The REL split manifest is the canonical inventory for the actor, effect, and
# generated data translation units.  Keep the hand-written program sources
# above explicit, while deriving the large asset-backed groups from the same
# manifest used by the decomp build so new split units cannot be omitted here.
fs = import('fs')
foresta_split_manifest = meson.project_source_root() / 'config/GAFE01_00/foresta/splits.txt'
foresta_dependency_paths = []

foreach split_line : fs.read(foresta_split_manifest).split('\n')
    if split_line.startswith('actor/') or \
       split_line.startswith('bg_item/') or \
       split_line.startswith('effect/') or \
       split_line.startswith('data/')
        foresta_dependency_paths += split_line.split(':')[0]
    endif
endforeach

if build_target == 'gc'
    foreach source_path : foresta_dependency_paths
        foresta_srcs += files(source_path)
    endforeach
else
    codewarrior_source_compat = libPorpoise_prj.get_variable('codewarrior_source_compat')
    source_root = meson.current_source_dir()
    project_include_root = meson.project_source_root() / 'include'

    compat_discovery = run_command(
        codewarrior_source_compat,
        'discover-splits',
        '--manifest', foresta_split_manifest,
        '--source-root', source_root,
        '--include-root', project_include_root,
        '--prefix', 'actor/',
        '--prefix', 'bg_item/',
        '--prefix', 'effect/',
        '--prefix', 'data/',
        check: true,
    )
    compat_source_paths = compat_discovery.stdout().strip().split('\n')
    compat_inputs = []

    foreach source_path : foresta_dependency_paths
        if compat_source_paths.contains(source_path)
            compat_inputs += files(source_path)
        else
            foresta_srcs += files(source_path)
        endif
    endforeach

    compat_symbols = custom_target(
        'foresta_host_external_symbols',
        output: 'foresta_host_external_symbols.json',
        depfile: 'foresta_host_external_symbols.d',
        command: [
            codewarrior_source_compat,
            'symbols',
            '--include-root', project_include_root,
            '--output', '@OUTPUT@',
            '--depfile', '@DEPFILE@',
        ],
    )
    compat_symbols_path = meson.current_build_dir() / 'foresta_host_external_symbols.json'
    compat_generator = generator(
        codewarrior_source_compat,
        output: '@PLAINNAME@.host.c',
        depfile: '@PLAINNAME@.host.d',
        arguments: [
            'adapt',
            '--input', '@INPUT@',
            '--output', '@OUTPUT@',
            '--source-root', source_root,
            '--symbols', compat_symbols_path,
            '--depfile', '@DEPFILE@',
        ],
        depends: [compat_symbols],
    )
    foresta_srcs += compat_generator.process(
        compat_inputs,
        preserve_path_from: source_root,
    )
endif
