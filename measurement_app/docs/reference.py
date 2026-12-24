"""Rebuild or check the C reference from the project's definitions and contracts."""
import re
import sys
from pathlib import Path

app = Path(__file__).resolve().parents[1]
modules = {
    "main": "Запуск и завершение",
    "akip_protocol": "АКИП-2205 · формат кадров",
    "akip_device": "АКИП-2205 · опрос и обмен с Windows",
    "lab_model": "Расчёт уставок и модель стенда",
    "itech_device": "ITECH IT6322A · USBTMC",
    "gpd_device": "GW Instek GPD-X303S · COM",
    "lab_experiment": "Запись теплового опыта",
    "thermal_control": "Регулятор температуры на стенде",
    "instrument_ui": "Окно стенда и мультиметр",
    "lab_ui": "Интерфейс источника и теплового опыта",
}
definition = re.compile(r'^((?:static )?\w+)\s+(\w+)\(([^;{}]*?)\)\s*\{', re.M)
functions = {}
for path in app.glob("*.c"):
    code = path.read_text(encoding="utf-8")
    for match in definition.finditer(code):
        ret, name, args = match.groups()
        end = code.index("\n}", match.end())
        functions[path.stem, name] = (ret, " ".join(args.split()), code[match.end():end])
assert set(p.stem for p in app.glob("*.c")) == set(modules)
assert set(modules) == set(m for m,n in functions)

# A signature in the implementation may use shorter argument names than the
# header. Compare the C types and array extents, while printing the actual names.
def prototype(ret, args):
    params = []
    for arg in args.split(','):
        arg = re.sub(r"\b\w+(?=(?:\[[^]]+\])*\s*$)", "", arg.strip())
        params.append(re.sub(r"\s+", "", arg))
    return ret, tuple(params)

declared = {}
for header in app.glob("*.h"):
    for ret, name, args in re.findall(r'^(\w+)\s+(\w+)\(([^;{}]*?)\);', header.read_text(encoding="utf-8"), re.M):
        declared[name] = prototype(ret, args)
implemented = {n: prototype(ret, args) for (_,n),(ret,args,_) in functions.items()
               if n != "main" and not ret.startswith("static ")}
if declared != implemented:
    raise ValueError([n for n in declared.keys() | implemented.keys()
                      if declared.get(n) != implemented.get(n)])
if "--list" in sys.argv:
    for module in modules:
        print(module)
        for (m,n),(ret,args,_) in functions.items():
            if m == module:
                print(n, args)
    sys.exit()

def callers(module, name, local):
    if name == "main":
        return "среда выполнения C при запуске EXE"
    if name == "glfw_error":
        return "GLFW после регистрации в main"
    names = []
    for (m, n), (_, _, body) in functions.items():
        if m != module and (local or (m, name) in functions):
            continue
        if re.search(r"\b" + name + r"\s*\(", body):
            names.append(n)
    return ", ".join(sorted(set(names))) or "отдельная точка API, в рабочем цикле вызовов нет"

contracts = {}
for line in (app / "docs/contracts.txt").read_text(encoding="utf-8").splitlines():
    if not line.strip():
        continue
    if line.startswith("# "):
        section = line[2:]
    else:
        key, info = line.split(" ", 1)
        assert (section,key) not in contracts
        contracts[section,key] = info
if contracts.keys() != functions.keys():
    raise ValueError(f"Missing: {functions.keys()-contracts.keys()}, extra: {contracts.keys()-functions.keys()}")

def generate():
    lines = [(app / "docs/contracts_intro.md").read_text(encoding="utf-8").rstrip()]
    for module, title in modules.items():
        entries = [(n,v) for (m,n),v in functions.items() if m == module]
        lines.extend(["", f"## {title}", "", f"Файл " + tag(module + ".c") + f" · функций {len(entries)}.", "",
                      "| Функция | Описание |", "| --- | --- |"])
        for name, (ret, args, _) in entries:
            params = [] if args == 'void' else args.split(', ')
            names = [re.sub(r'\[.*','',p).split()[-1].strip('*') for p in params]
            purpose, inputs, output = contracts[module, name].split('|')
            if len(names) != len(inputs.split(';')) and not (not names and not inputs):
                raise ValueError((name,names,inputs))
            fields = ", ".join(tag(n) + " — " + v.strip() for n,v in zip(names,inputs.split(';')))
            signature = tag(f"{ret} {name}({args})")
            caller = callers(module,name,ret.startswith('static '))
            info = f"{purpose}. **Параметры** {fields or 'отсутствуют'}. **Результат** {output}. **Кто вызывает** {caller}."
            lines.append(f"| {signature} | {info} |")
    return '\n'.join(lines)+'\n'

def tag(text):
    return chr(96)+text+chr(96)

reference = app / "INSTRUMENT_FUNCTIONS.md"
content = generate()
if "--check" in sys.argv:
    if reference.read_text(encoding="utf-8") != content:
        raise SystemExit("INSTRUMENT_FUNCTIONS.md is outdated")
else:
    reference.write_text(content, encoding="utf-8")
print("Functions:",len(functions),"public including main:",sum(not ret.startswith('static ') for ret,_,_ in functions.values()))
