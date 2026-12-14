"""Index GPUI Kit's released component docs and native stories at one git revision."""
import argparse
import io
import json
import re
import subprocess
import tarfile
from pathlib import Path

REVISION = 'e4017e99e9bf629be9122f70dd29906b9c702b71'
PACKAGE = Path(__file__).resolve().parents[1]
DOCS = 'website/component/'
STORIES = 'crates/story/src/stories/'
SRC = 'crates/component/src/'
MODULES = {
    'alert-dialog':'dialog/alert_dialog', 'calendar':'time/calendar', 'date-picker':'time/date_picker',
    'data-table':'table/data_table', 'dropdown-button':'button/dropdown_button', 'editor':'input/editor',
    'editor-diff':'diff', 'focus-trap':'crates/base/src/focus_trap.rs', 'input-group':'input/group',
    'number-input':'input/number_input', 'otp-input':'input/otp_input', 'scrollable':'scroll',
    'scrollbar':'scroll', 'settings':'setting', 'tabs':'tab', 'text-view':'text', 'textarea':'input/textarea',
    'theme-colors':'theme', 'time-field':'time/time_field', 'toggle':'button/toggle'
}
SHARED_STORIES = {'focus-trap':'dialog','plot':'chart','scrollable':'scrollbar',
                  'text-view':'welcome','title-bar':'welcome','theme':'theme'}
# Public widgets without their own documentation page or native story.
EXTRA = {'link':'Link','searchable-list':'SearchableList','window-border':'WindowBorder',
         'button-group':'ButtonGroup','progress-circle':'ProgressCircle'}
MODULES.update({'button-group':'button/button_group','progress-circle':'progress/progress_circle'})


def public_renderers(repo):
    # This index also finds compound controls with no dedicated top-level story.
    archive=subprocess.check_output(['git','-C',repo,'archive',REVISION,SRC])
    renderers=[]
    with tarfile.open(fileobj=io.BytesIO(archive)) as files:
        for member in files:
            if not member.isfile() or not member.name.endswith('.rs'):
                continue
            source=files.extractfile(member).read().decode()
            declarations=set(re.findall(r'^pub (?:struct|enum) (\w+)',source,re.M))
            for m in re.finditer(r'^impl(?:<[^{};]+?>)?\s+(?:[\w:]+::)?(Render(?:Once)?)\s+for\s+(\w+)',source,re.M):
                trait,name=m.groups()
                if name in declarations:
                    renderers.append(dict(name=name,trait=trait,source=member.name,line=1+source.count('\n',0,m.start())))
    return sorted(renderers,key=lambda r:(r['name'],r['source']))


def inventory(repo):
    def git(*args):
        return subprocess.check_output(['git','-C',repo,*args],text=True)
    paths = set(git('ls-tree','-r','--name-only',REVISION).splitlines())
    def read(path):
        return git('show',f'{REVISION}:{path}')
    stories = {}
    for path in sorted(paths):
        match = re.fullmatch(STORIES+r'([\w]+)_story(?:\.rs|/mod\.rs)',path)
        if match:
            stories[match[1].replace('_','-')] = path
    consumed = set()
    entries = {}
    def record(slug, title, doc=None, story=None):
        path=stories.get(story or slug)
        if path:
            consumed.add(path)
        module=MODULES.get(slug,slug.replace('-','_'))
        impl=next((p for p in [module,SRC+module+'.rs',SRC+module+'/mod.rs'] if p in paths),None)
        sections=[]
        name=description=None
        if path:
            rust=read(path)
            if path.endswith('/theme_story/mod.rs'):
                rust=read(STORIES+'theme_story/color_theme_story.rs')
            elif path.endswith('/chart_story.rs'):
                rust=read(STORIES+'chart_story/chart_story.rs')
            title_fn=re.search(r'fn title\(\)\s*->[^{}]+\{\s*"([^"]+)"',rust)
            desc_fn=re.search(r'fn description\(\)\s*->[^{}]+\{\s*"((?:\\.|[^"\\])*)"',rust,re.S)
            if desc_fn:
                description=re.sub(r'\\\n\s*','',desc_fn[1]).replace(r'\"','"')
            if title_fn:
                name=title_fn[1]
            sections=list(dict.fromkeys(re.findall(r'\bsection\(\s*"([^"\n]+)"',rust)))
        entries[slug]={k:v for k,v in dict(title=title,doc=doc,story=path,storyName=name,description=description,source=impl,sections=sections).items() if v}
    for path in sorted(paths):
        if path.startswith(DOCS) and Path(path).suffix=='.md' and Path(path).stem!='index':
            slug=Path(path).stem.replace('_','-')
            title=re.search(r'^title:\s*(.+)$',read(path).split('---',2)[1],re.M)[1].strip()
            record(slug,title,path,SHARED_STORIES.get(slug))
    for slug,path in stories.items():
        if path not in consumed:
            title=re.search(r'fn title\(\).*?\{\s*"([^"]+)"',read(path),re.S)
            record(slug,title[1] if title else slug.replace('-',' ').title(),story=slug)
    for slug,title in EXTRA.items():
        if slug not in entries:
            record(slug,title,story={'button-group':'button','progress-circle':'progress'}.get(slug))
    return dict(upstream='longbridge/gpui-kit',revision=REVISION,components=dict(sorted(entries.items())),
                publicRenderers=public_renderers(repo))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('repo',type=Path)
    p.add_argument('--check',action='store_true')
    args=p.parse_args()
    dest=PACKAGE/'gallery/component-catalog.json'
    result=json.dumps(inventory(args.repo),indent=2,ensure_ascii=False)+'\n'
    if args.check:
        if dest.read_text()!=result:
            p.exit(1,'Component catalog differs from pinned source\n')
    else:
        dest.write_text(result)
