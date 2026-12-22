"""Gera runtime/d3d9_sigs.h a partir do d3d9.h (cabeçalhos nativos do DXVK).

Cada método vira uma assinatura de uma letra por argumento, usada pela
ponte para converter os argumentos do código x86 (32 bits) para o host:
  u = inteiro de 32 bits      f = float        p = ponteiro para dados
  i = interface de entrada    O = interface de saída (T**); o tipo vai em `outs` (uma letra por O)
  h = HANDLE* (sempre NULL)   w = HWND         V = void** / HDC* (método especial)
Retorno: i = inteiro, f = float, m = HMONITOR.

Uso: python d3d9_sigs.py <dxvk>/include/native/directx/d3d9.h runtime/d3d9_sigs.h
"""
import re
import sys

src = open(sys.argv[1]).read()
ifaces = ["IDirect3D9", "IDirect3DDevice9", "IDirect3DSwapChain9", "IDirect3DResource9",
          "IDirect3DSurface9", "IDirect3DVolume9", "IDirect3DVertexBuffer9", "IDirect3DIndexBuffer9",
          "IDirect3DBaseTexture9", "IDirect3DTexture9", "IDirect3DCubeTexture9", "IDirect3DVolumeTexture9",
          "IDirect3DVertexDeclaration9", "IDirect3DVertexShader9", "IDirect3DPixelShader9",
          "IDirect3DStateBlock9", "IDirect3DQuery9"]


OUT_LETTER = {"IDirect3D9": "a", "IDirect3DDevice9": "d", "IDirect3DSwapChain9": "s", "IDirect3DSurface9": "S",
              "IDirect3DVolume9": "v", "IDirect3DVertexBuffer9": "B", "IDirect3DIndexBuffer9": "I",
              "IDirect3DBaseTexture9": "b", "IDirect3DTexture9": "T", "IDirect3DCubeTexture9": "C",
              "IDirect3DVolumeTexture9": "X", "IDirect3DVertexDeclaration9": "D", "IDirect3DVertexShader9": "Q",
              "IDirect3DPixelShader9": "P", "IDirect3DStateBlock9": "K", "IDirect3DQuery9": "Y"}


def out_type(a):
    m = re.search(r"(IDirect3D\w*9)\s*\*\s*\*", a)
    return OUT_LETTER[m.group(1)] if m else ""


def arg_kind(a):
    a = a.strip()
    if not a or a == "THIS":
        return ""
    t = re.sub(r"\b(const|CONST|struct)\b", "", a)
    t = re.sub(r"\s+", " ", t).strip()
    if t.startswith("void**") or t.startswith("void **") or t.startswith("HDC*") or t.startswith("HDC *"):
        return "V"
    if re.match(r"IDirect3D\w*9\s*\*\s*\*", t):
        return "O"
    if re.match(r"IDirect3D\w*9\s*\*", t):
        return "i"
    if re.match(r"HANDLE\s*\*", t):
        return "h"
    if t.startswith("HWND"):
        return "w"
    if t.startswith("float ") and "*" not in t:
        return "f"
    if "*" in t or t.startswith("REFIID") or t.startswith("REFGUID"):
        return "p"
    return "u"


out = ["/* Gerado por tools/d3d9_sigs.py a partir do d3d9.h. Não editar. */",
       "typedef struct { const char *name; const char *sig; char ret; const char *outs; } D3DSig;"]
for name in ifaces:
    m = re.search(r"DECLARE_INTERFACE_\(%s\s*,\s*\w+\)\s*\{(.*?)\};" % name, src, re.S)
    body = m.group(1)
    meths = re.findall(r"STDMETHOD(?:_\(\s*([\w ]+?)\s*,\s*(\w+)\)|\((\w+)\))\s*\(THIS_?\s*(.*?)\)\s*PURE;", body, re.S)
    out.append(f"static const D3DSig sig_{name}[] = {{")
    for rtype, n1, n2, args in meths:
        mname = n1 or n2
        rtype = (rtype or "HRESULT").strip()
        ret = "f" if rtype == "float" else "m" if rtype == "HMONITOR" else "i"
        sig = "".join(arg_kind(a) for a in args.split(",")) if args.strip() else ""
        outs = "".join(out_type(a) for a in args.split(","))
        out.append(f'  {{"{mname}", "{sig}", \'{ret}\', "{outs}"}},')
    out.append("};")
    out.append(f"#define N_{name} {len(meths)}")
open(sys.argv[2], "w").write("\n".join(out) + "\n")
