"""Script action / condition / parameter type numbers, read from the engine's Scripts.h."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
from zh2paths import REPO  # noqa: E402
SCRIPTS_H = os.path.join(REPO, 'GeneralsMD', 'Code', 'GameEngine', 'Include', 'GameLogic', 'Scripts.h')


def _enum(text, name):
    m = re.search(r'enum\s+' + name + r'\s*\{(.*?)\}', text, re.S)
    body = re.sub(r'//[^\n]*', '', m.group(1))
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    out, v = {}, -1
    for item in body.split(','):
        item = item.strip()
        if not item:
            continue
        if '=' in item:
            k, val = [s.strip() for s in item.split('=', 1)]
            try:
                v = int(val, 0)
            except ValueError:
                v = out[val]
        else:
            k, v = item, v + 1
        out[k] = v
    return out


_text = open(SCRIPTS_H, encoding='latin1').read()
ACTIONS = _enum(_text, 'ScriptActionType')
CONDITIONS = _enum(_text, 'ConditionType')
PARAMS = _enum(_text, 'ParameterType')
ACTION_NAMES = {v: k for k, v in ACTIONS.items()}
CONDITION_NAMES = {v: k for k, v in CONDITIONS.items()}
PARAM_NAMES = {v: k for k, v in PARAMS.items()}

SCRIPT_ENGINE_CPP = os.path.join(REPO, 'GeneralsMD', 'Code', 'GameEngine', 'Source', 'GameLogic', 'ScriptEngine', 'ScriptEngine.cpp')


def _templates(text, kind):
    """internal name -> (parameter type names, ui strings) from the ScriptEngine template table."""
    out = {}
    pat = re.compile(r'curTemplate = &m_' + kind + r'Templates\[\w+::(\w+)\];(.*?)(?=curTemplate = &m_|\Z)', re.S)
    for m in pat.finditer(text):
        body = m.group(2)
        params = re.findall(r'm_parameters\[\d+\]\s*=\s*Parameter::(\w+)', body)
        ui = re.findall(r'm_uiStrings\[\d+\]\s*=\s*"([^"]*)"', body)
        out[m.group(1)] = (params, ui)
    return out


_cpp = open(SCRIPT_ENGINE_CPP, encoding='latin1').read()
ACTION_PARAMS = _templates(_cpp, 'action')
CONDITION_PARAMS = _templates(_cpp, 'condition')
