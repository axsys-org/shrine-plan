"""Independent AT-SPI client and isolated native renderer replay for ordinary prepared controls."""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import subprocess
import sys
import time


def client(slug):
    import gi
    gi.require_version('Atspi','2.0')
    from gi.repository import Atspi, GLib
    desktop=Atspi.get_desktop(0)
    def pump():
        while GLib.MainContext.default().iteration(False):pass
    def wait(fn,why,timeout=8):
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            pump()
            if (r:=fn()):return r
            time.sleep(.025)
        raise RuntimeError('Timeout '+why)
    def children(node):
        node.clear_cache()
        return [o for i in range(node.get_child_count()) if (o:=node.get_child_at_index(i))]
    def app():
        return next((a for a in children(desktop) if a.get_name()=='Goobase'),None)
    if slug in ('off','dormant'):
        until=time.monotonic()+.75
        while time.monotonic()<until:
            pump()
            assert app() is None,'accessibility-disabled application registered'
            time.sleep(.05)
        return dict(noRegistration=True)
    a=wait(app,'native application')
    window=wait(lambda:next(iter(children(a)),None),'application window')
    assert window.get_role()==Atspi.Role.FRAME
    def lookup(name,role):
        return next((n for n in children(window) if n.get_role()==role and n.get_name()==name),None)
    def state(o,s):
        o.clear_cache()
        return o.get_state_set().contains(s)
    if slug=='navigation':
        old=wait(lambda:lookup('Product updates',Atspi.Role.CHECK_BOX),'old checkbox')
        button=wait(lambda:lookup('‹  Components',Atspi.Role.PUSH_BUTTON),'Components button')
        assert state(button,Atspi.StateType.SHOWING) and button.do_action(0)
        wait(lambda:not lookup('Product updates',Atspi.Role.CHECK_BOX),'checkbox removed')
        try:
            old.do_action(0)
        except GLib.Error:
            pass  # A retired AT object may already be unexported.
        return dict(navigated=True,retiredCheckboxUnavailable=True)
    if slug=='checkbox':
        on='Product updates';role=Atspi.Role.CHECK_BOX
        disabled='Checked'
    elif slug=='radio':
        on='Express delivery';role=Atspi.Role.RADIO_BUTTON
        disabled='Store pickup'
    else:
        on='Security alerts';role=getattr(Atspi.Role,'SWITCH',Atspi.Role.TOGGLE_BUTTON)
        disabled='Automatically download new episodes'
    target=wait(lambda:lookup(on,role),on)
    off=wait(lambda:lookup(disabled,role),disabled)
    assert state(target,Atspi.StateType.ENABLED) and state(target,Atspi.StateType.SHOWING)
    assert not state(off,Atspi.StateType.ENABLED),(off.get_accessible_id(),off.get_state_set().get_states())
    assert off.get_n_actions()==0
    before=state(off,Atspi.StateType.CHECKED)
    off.do_action(0)  # ATK acknowledges queueing before its action guard runs.
    time.sleep(.09)
    assert state(off,Atspi.StateType.CHECKED)==before
    assert not state(target,Atspi.StateType.CHECKED)
    if slug=='checkbox':
        mixed=wait(lambda:lookup('All files',role),'parent checkbox')
        assert state(mixed,Atspi.StateType.INDETERMINATE)
        assert state(off,Atspi.StateType.CHECKED)
    assert target.get_n_actions()==1 and target.get_action_name(0)=='toggle'
    assert target.do_action(0)
    wait(lambda:state(target,Atspi.StateType.CHECKED),'checked on retained object')
    wait(lambda:state(target,Atspi.StateType.FOCUSED),'native and AT keyboard focus')
    assert lookup(on,role)==target,'identity changed'
    if slug=='radio':
        standard=wait(lambda:lookup('Standard delivery',role),'previous selection')
        assert not state(standard,Atspi.StateType.CHECKED)
    # Navigation buttons have a press action, and navigation removes the old object.
    radio=wait(lambda:lookup('‹  Components',Atspi.Role.PUSH_BUTTON),'named navigation button')
    if slug=='checkbox':
        assert radio.get_action_name(0)=='press'
    return dict(disabledId=off.get_accessible_id(),name=on,role=target.get_role_name(),enabled=True,disabledRejected=True,
                checked=True,focused=True,stableObject=True,buttonName=radio.get_name(),id=target.get_accessible_id())


def replay():
    from check_virtual_pane import PACKAGE, Seat
    from headless_wayland import private_seat,running,wait_for
    p=argparse.ArgumentParser()
    p.add_argument('out',type=Path)
    p.add_argument('--renderer',type=Path,required=True)
    p.add_argument('--probe',type=Path,help='Use the Wayland input probe for keyboard focus')
    p.add_argument('--bench',type=Path,help='optional compiled bench_accessible_controls.cpp')
    p.add_argument('--only',nargs='+',choices=('off','dormant','checkbox','radio','switch'),default=('off','dormant','checkbox','radio','switch'))
    args=p.parse_args()
    folder=args.out.resolve()
    folder.mkdir(parents=True,exist_ok=False)
    answers={}
    with ExitStack() as resources:
        env=resources.enter_context(private_seat('sway','swaymsg',240,folder/'sway.log',isolate_bus=True))
        env=dict(env,AT_SPI_BUS_ADDRESS=env['DBUS_SESSION_BUS_ADDRESS'],GIO_USE_VFS='local')
        env.pop('NO_AT_BRIDGE',None)
        resources.enter_context(running(['/usr/lib/at-spi2-registryd'],env,folder/'registry.log'))
        Seat(env,None).sway('output HEADLESS-1 mode --custom 1000x900@240Hz')
        for mode in args.only:
            slug='checkbox' if mode in ('off','dormant') else mode
            trace=folder/(mode+'.jsonl')
            with ExitStack() as procs:
                app_env=dict(env)
                if mode=='off':app_env['NO_AT_BRIDGE']='1'
                if mode=='dormant':
                    app_env.pop('AT_SPI_BUS_ADDRESS',None)
                    app_env.pop('GTK_A11Y',None)
                cmd=[PACKAGE/'bin/petafab-gallery','--page','component/'+slug,'--trace',trace,'--renderer',args.renderer.resolve(),'--fullscreen']
                app=procs.enter_context(running(cmd,app_env,folder/(mode+'-native.log')))
                def rows():
                    if not trace.exists(): return []
                    return [json.loads(line) for line in trace.read_bytes().splitlines() if line.endswith(b'}')]
                def last():
                    frames=rows()
                    return frames[-1] if frames else {}
                wait_for(lambda:last().get('page')=='catalog/component/'+slug,app,'native controls',30)
                # A headless output starts without keyboard capability. Keep a virtual keyboard attached
                # so the compositor grants ordinary Wayland keyboard focus to the fullscreen surface.
                attach=[args.probe.resolve(),'--keyboard-seat'] if args.probe else ['wtype','-M','shift','-m','shift','-s','60000']
                procs.enter_context(running(attach,env,folder/(mode+'-keyboard.log')))
                time.sleep(.2)
                result=subprocess.run([sys.executable,Path(__file__).resolve(),'--client',mode],capture_output=True,text=True,env=env,timeout=30)
                if result.returncode:raise RuntimeError(result.stderr)
                answers[mode]=json.loads(result.stdout)
                if mode not in ('off','dormant'):
                    key=answers[mode]['id']
                    wait_for(lambda:any(n['id']==key and n.get('value')=='true' for n in last()['items']),app,'host accepted AT action')
                    assert any(r['event']['type']==('activate' if mode=='radio' else 'input') and r['event'].get('id')==key for r in rows())
                    assert not any(r['event'].get('id')==answers[mode]['disabledId'] and r['event']['type'] in ('activate','input') for r in rows())
                    answers[mode]['hostDispatch']=True
                    Seat(env,None).shot(folder/(mode+'-activated.png'))
                    if mode=='checkbox' and args.bench:
                        benchmark=subprocess.run([args.bench.resolve(),trace],env=env,capture_output=True,text=True,timeout=30)
                        if benchmark.returncode:raise RuntimeError(benchmark.stderr)
                        answers['projection']=json.loads(benchmark.stdout)
                    if mode=='checkbox':
                        nav=subprocess.run([sys.executable,Path(__file__).resolve(),'--client','navigation'],capture_output=True,text=True,env=env,timeout=20)
                        if nav.returncode:raise RuntimeError(nav.stderr)
                        answers['pushButton']=json.loads(nav.stdout)
                        wait_for(lambda:last().get('page')=='catalog',app,'return to catalog')
                        history=rows()
                        index=next(i for i,r in enumerate(history) if r['event'].get('id')=='catalog/back')
                        assert not any(r['event'].get('id')==key for r in history[index+1:])
    (folder/'verified.json').write_text(json.dumps(answers,indent=2)+'\n')
    print(json.dumps(answers))


if __name__=='__main__':
    if len(sys.argv)>1 and sys.argv[1]=='--client':print(json.dumps(client(sys.argv[2])))
    else:replay()
