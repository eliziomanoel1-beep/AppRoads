#!/usr/bin/env python3
"""Gera resources/drainage/dnit_ipr736_superficial.json.

Fonte ÚNICA: DNIT IPR-736, Emenda 2 (capítulo 1), republicada em 04/03/2024, que substitui os desenhos
de 2018. Medidas em cm, copiadas dos desenhos e quadros da Emenda 2. A geometria é montada a partir das
cotas; a área (ou o volume) de concreto de cada peça é comparada com o quadro de consumos do álbum.

    python3 tools/gerar_drenagem_superficial.py            grava o catálogo e mostra a conferência
"""
import json
import math
import os

SAIDA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "resources", "drainage", "dnit_ipr736_superficial.json")
C20, C25 = "Concreto fck ≥ 20 MPa (m³)", "Concreto fck ≥ 25 MPa (m³)"
ESC, API, COMP, FORMA, ACO = "Escavação (m³)", "Apiloamento (m²)", "Compactação (m³)", "Fôrma (m²)", "Aço CA-50 (kg)"
GUIA, ARG, GRAMA = "Guia de madeira (m)", "Argamassa de cimento e areia (m³)", "Grama (m²)"
LEIVA = 5  # espessura desenhada da grama ou do solo (o álbum não cota)
CONV = "Consumos do método convencional; na extrusão não há guia de madeira nem argamassa."
VISUAL = "A espessura de 5 cm do revestimento é só para aparecer no 3D: o álbum não cota."
familias, conferencia = [], []


def r(v):
    v = round(v, 3)
    return int(v) if v == int(v) else v


def rr(pts):
    return [[r(c) for c in p] for p in pts]


def area(p):
    return abs(sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p)))) / 2


def familia(codigo, nome, grupo, desenho, tipo="linear", nota=""):
    f = {"codigo": codigo, "nome": nome, "grupo": grupo, "tipo": tipo, "desenho": desenho, "nota": nota, "dispositivos": []}
    familias.append(f)
    return f


def disp(f, codigo, medidas, consumos, pecas, fundo=(0, 0), calc=None, album=None, **extra):
    d = {"codigo": codigo, "medidas": [[k, v] for k, v in medidas], "consumos": [[k, v] for k, v in consumos], "fundo": [r(fundo[0]), r(fundo[1])], "pecas": pecas}
    d.update(extra)
    f["dispositivos"].append(d)
    if calc is not None:
        conferencia.append((codigo, calc, album))


# ------------------------------------------------------------------ Canais: face interna + espessura
def cruz(p, d, q, e):
    t = ((q[0] - p[0]) * e[1] - (q[1] - p[1]) * e[0]) / (d[0] * e[1] - d[1] * e[0])
    return (p[0] + d[0] * t, p[1] + d[1] * t)


def canal(face, t, direita="nivel"):
    """face: pontos internos da esquerda para a direita. A borda esquerda é cortada no nível;
    a direita, no nível ou na vertical (encosto no acostamento)."""
    seg = []
    for a, b in zip(face, face[1:]):
        l = math.hypot(b[0] - a[0], b[1] - a[1])
        d = ((b[0] - a[0]) / l, (b[1] - a[1]) / l)
        seg.append(((a[0] + d[1] * t, a[1] - d[0] * t), d))
    fora = [cruz(seg[0][0], seg[0][1], face[0], (1, 0))]
    for (p, d), (q, e) in zip(seg, seg[1:]):
        fora.append(cruz(p, d, q, e))
    fora.append(cruz(seg[-1][0], seg[-1][1], face[-1], (0, 1) if direita == "vertical" else (1, 0)))
    return list(face) + fora[::-1]


def desloca(p, dx, espelha=False):
    return [((-x if espelha else x) + dx, z) for x, z in p]


def canteiro_de_corte(x0, vol):
    # Leira do lado do corte: base mínima de 300, taludes 1:1, altura pela compactação do quadro.
    h = (300 - math.sqrt(300 ** 2 - 4 * vol * 1e4)) / 2
    return [(x0, 0), (x0 + 300, 0), (x0 + 300 - h, h), (x0 + h, h)]


def cunha_de_aterro(x0, vol):
    # Enchimento entre o pé do aterro (a 100 da valeta) e a valeta; altura pela compactação do quadro.
    lo, hi = 1.0, 400.0
    for _ in range(60):
        h = (lo + hi) / 2
        a, c, b = (x0 - 100 - 1.5 * h, h), (x0 - 60, 0.12 * h), (x0, 0)
        cur = [((1 - k / 8) ** 2 * a[0] + 2 * k / 8 * (1 - k / 8) * c[0] + (k / 8) ** 2 * b[0],
                (1 - k / 8) ** 2 * a[1] + 2 * k / 8 * (1 - k / 8) * c[1] + (k / 8) ** 2 * b[1]) for k in range(9)]
        p = [(x0 - 100, 0)] + cur[::-1]
        lo, hi = (h, hi) if area(p) < vol * 1e4 else (lo, h)
    return p


for corte in (True, False):
    s, nome, des = ("VPC", "Valeta de proteção de corte", "1.1") if corte else ("VPA", "Valeta de proteção de aterro", "1.2")
    leira = ("A leira do lado do corte tem a base mínima de 300 do álbum; a altura sai da compactação do quadro."
             if corte else "O enchimento até o pé do aterro tem os 100 do álbum; a altura sai da compactação do quadro.")
    leira += " A grama sobre a leira entra nos consumos, mas não é desenhada."
    fg = familia(s + "G", nome + " em grama", "Valetas", des + " (a)", nota=leira + " " + VISUAL)
    fc = familia(s + "C", nome + " em concreto", "Valetas", des + " (b)", nota=leira + " " + CONV)
    ft = familia(s + "T", nome + " sem revestimento", "Valetas", des + " (a)", nota=leira + " " + VISUAL)
    for larg, base, esc, api, gr, e2, a2, conc, guia in ((160, 100, 0.39, 1.8485, 3.697, 0.5496, 2.1411, 0.1596, 1.0706), (120, 60, 0.27, 1.4485, 2.897, 0.3976, 1.7411, 0.1276, 0.8706)):
        W, B = larg / 2, base / 2
        face = [(-W, 0), (-B, -30), (B, -30), (W, 0)]
        med = [("Largura", larg), ("Base", base), ("Altura", 30), ("Largura do talude", 30)]
        for f, mat, t in ((fg, "grass", LEIVA), (ft, "soil", LEIVA), (fc, "concrete", 8)):
            sec = canal(face, t)
            borda = max(p[0] for p in sec)
            solo = canteiro_de_corte(borda, e2 if t == 8 else esc) if corte else cunha_de_aterro(-borda, e2 if t == 8 else esc)
            pecas = [{"material": mat, "secao": rr(sec)}, {"material": "soil", "secao": rr(solo)}]
            cod = "%s %d-30" % (f["codigo"], larg)
            if t == 8:
                disp(f, cod, med + [("Espessura", 8)], [(ESC, e2), (API, a2), (COMP, e2), (C20, conc), (GUIA, guia), (ARG, 0.0001), (GRAMA, a2)], pecas, (0, -30), area(sec) / 1e4, conc)
            else:
                q = [(ESC, esc), (API, api), (COMP, esc)] + ([(GRAMA, gr)] if mat == "grass" else [])
                disp(f, cod, med, q, pecas, (0, -30), area(face) / 1e4, esc)

# ------------------------------------------------------------------ Sarjetas (origem na borda do acostamento)
def triangular(a, b, h):  # a: lado do talude, b: lado do acostamento; desenhada com o acostamento à esquerda
    return [(-(a + b), 0), (-b, -h), (0, 0)]


LADO = "O ponto desenhado é a borda do acostamento e a sarjeta fica à direita do sentido do desenho; use Espelhar para o outro lado. "
f = familia("STC", "Sarjeta triangular de concreto", "Sarjetas", "1.3 (a)", nota=LADO + CONV)
for cod, a, b, h, esc, api, conc, guia, des in (
        ("150-30", 30, 120, 30, 0.3639, 1.8118, 0.1389, 0.9059, "1.3 (a)"), ("125-25", 25, 100, 25, 0.2730, 1.5349, 0.1168, 0.7675, "1.3 (a)"),
        ("100-20", 20, 80, 20, 0.1946, 1.2581, 0.0946, 0.6291, "1.3 (a)"), ("80-15", 15, 65, 15, 0.1364, 1.0294, 0.0763, 0.5147, "1.3 (a)"),
        ("150-32", 22, 128, 32, 0.3825, 1.8538, 0.1425, 0.9269, "1.3 (b)"), ("125-27", 17, 108, 27, 0.2888, 1.5742, 0.1201, 0.7871, "1.3 (b)"),
        ("100-21", 14, 86, 21, 0.2018, 1.2836, 0.0968, 0.6418, "1.3 (b)"), ("80-17", 12, 68, 17, 0.1466, 1.0551, 0.0786, 0.5276, "1.3 (b)"),
        ("108-25", 8, 100, 25, 0.2447, 1.4488, 0.1097, 0.7244, "1.4"), ("88-20", 8, 80, 20, 0.1773, 1.1917, 0.0893, 0.5959, "1.4"), ("73-15", 8, 65, 15, 0.1276, 0.9839, 0.0728, 0.4920, "1.4")):
    sec = canal(triangular(a, b, h), 8, "vertical")
    disp(f, "STC " + cod, [("Largura", a + b), ("Lado do talude", a), ("Lado do acostamento", b), ("Altura", h), ("Espessura", 8)],
         [(ESC, esc), (API, api), (C20, conc), (GUIA, guia), (ARG, 0.0001)], [{"material": "concrete", "secao": rr(desloca(sec, 0, True))}], (b, -h), area(sec) / 1e4, conc, desenho=des)
fg = familia("STG", "Sarjeta triangular de grama", "Sarjetas", "1.5", nota=LADO + VISUAL)
ft = familia("STT", "Sarjeta triangular sem revestimento", "Sarjetas", "1.5", nota=LADO + VISUAL)
for cod, a, b, h, esc, api in (("125-25", 25, 100, 25, 0.1563, 1.3843), ("100-20", 20, 80, 20, 0.1, 1.1075), ("80-15", 15, 65, 15, 0.06, 0.8792)):
    face = triangular(a, b, h)
    sec = rr(desloca(canal(face, LEIVA, "vertical"), 0, True))
    med = [("Largura", a + b), ("Lado do talude", a), ("Lado do acostamento", b), ("Altura", h)]
    disp(fg, "STG " + cod, med, [(ESC, esc), (API, api), (GRAMA, api)], [{"material": "grass", "secao": sec}], (b, -h), area(face) / 1e4, esc)
    disp(ft, "STT " + cod, med, [(ESC, esc), (API, api)], [{"material": "soil", "secao": sec}], (b, -h))
fc = familia("SZC", "Sarjeta trapezoidal de concreto", "Sarjetas", "1.6", nota=LADO + CONV)
fg = familia("SZG", "Sarjeta trapezoidal de grama", "Sarjetas", "1.6", nota=LADO + VISUAL)
ft = familia("SZT", "Sarjeta trapezoidal sem revestimento", "Sarjetas", "1.6", nota=LADO + VISUAL)
for cod, l, esc, api, conc, guia, eg, ag in (("90-30", 30, 0.3131, 1.5142, 0.1331, 0.7571, 0.18, 1.1485), ("60-20", 20, 0.1749, 1.1314, 0.0949, 0.5657, 0.08, 0.7657)):
    face = [(-3 * l, 0), (-2 * l, -l), (-l, -l), (0, 0)]
    med = [("Largura", 3 * l), ("Base", l), ("Largura do talude", l), ("Altura", l)]
    sec = canal(face, 10)
    disp(fc, "SZC " + cod, med + [("Espessura", 10)], [(ESC, esc), (API, api), (C20, conc), (GUIA, guia), (ARG, 0.0001)],
         [{"material": "concrete", "secao": rr(desloca(sec, 0, True))}], (1.5 * l, -l), area(sec) / 1e4, conc)
    fina = rr(desloca(canal(face, LEIVA), 0, True))
    disp(fg, "SZG " + cod, med, [(ESC, eg), (API, ag), (GRAMA, ag)], [{"material": "grass", "secao": fina}], (1.5 * l, -l), area(face) / 1e4, eg)
    disp(ft, "SZT " + cod, med, [(ESC, eg), (API, ag)], [{"material": "soil", "secao": fina}], (1.5 * l, -l))

EIXO = "O ponto desenhado é o eixo da sarjeta. Escavação e apiloamento ficam com a terraplenagem. "
f1 = familia("STCC", "Sarjeta triangular de canteiro central de concreto", "Canteiro central", "1.7 (a)", nota=EIXO + CONV)
f2 = familia("SZCC", "Sarjeta trapezoidal de canteiro central de concreto", "Canteiro central", "1.7 (a)", nota=EIXO + CONV)
f3 = familia("STCG", "Sarjeta triangular de canteiro central de grama", "Canteiro central", "1.7 (b)", nota=EIXO + "A grama só pode ser contada uma vez entre as disciplinas. " + VISUAL)
for cod, w, h, c1, g1, a1, c2, g2, a2 in (("100-25", 50, 25, 0.1054, 0.7590, 0.0001, 0.1390, 0.7864, 0.0001), ("140-35", 70, 35, 0.1412, 0.9827, 0.0001, 0.1873, 1.0278, 0.0002)):
    sec = canal([(-w, 0), (0, -h), (w, 0)], 8)
    disp(f1, "STCC " + cod, [("Largura", 2 * w), ("Altura", h), ("Espessura", 8)], [(C20, c1), (GUIA, g1), (ARG, a1)], [{"material": "concrete", "secao": rr(sec)}], (0, -h), area(sec) / 1e4, c1)
    sec = canal([(-w, 0), (-w / 2, -h), (w / 2, -h), (w, 0)], 10)
    disp(f2, "SZCC " + cod, [("Largura", 2 * w), ("Base", w), ("Altura", h), ("Espessura", 10)], [(C20, c2), (GUIA, g2), (ARG, a2)], [{"material": "concrete", "secao": rr(sec)}], (0, -h), area(sec) / 1e4, c2)
for cod, w, h, g in (("100-25", 50, 25, 1.118), ("140-35", 70, 35, 1.5652), ("200-25", 100, 25, 2.0616), ("300-37,5", 150, 37.5, 3.0923)):
    disp(f3, "STCG " + cod, [("Largura", 2 * w), ("Altura", h)], [(GRAMA, g)], [{"material": "grass", "secao": rr(canal([(-w, 0), (0, -h), (w, 0)], LEIVA))}], (0, -h), 2 * math.hypot(w, h) / 100, g)

# ------------------------------------------------------------------ Transposição de sarjetas
f = familia("TSS", "Transposição de segmento de sarjeta", "Transposição", "1.9",
            nota="Consumos por metro de transposição, com as lajes de 50 cm. Desenhada de ponta a ponta com a seção do corte B-B'; as rampas das duas extremidades (84 cm) não são desenhadas. Apoio da laje de 17,5 cm (álbum: 15 a 20). O ponto desenhado é o eixo da laje, no nível do acostamento.")
for l, para, esc, c20, c25, fo, aco in ((120, "STC 73-15, STC 80-17, SZC 60-20", 0.4998, 0.7579, 0.252, 3.1656, 24.4548), (130, "STC 80-15, STC 88-20", 0.5047, 0.7649, 0.273, 3.3496, 26.2533),
                                        (140, "STC 100-21", 0.4909, 0.7484, 0.294, 3.5336, 28.0518), (150, "STC 100-20, STC 108-25, SZC 90-30", 0.5031, 0.7637, 0.315, 3.7176, 29.8503),
                                        (170, "STC 125-25, STC 125-27", 0.5026, 0.7637, 0.357, 4.0856, 39.2548), (200, "STC 150-30, STC 150-32", 0.5146, 0.779, 0.42, 4.6376, 45.5971)):
    m = l / 2
    base = [(-m - 84, -15), (-m + 17.5, -15), (-m + 17.5, 0), (-m, 0), (-m, 21), (-m - 84, 0)]
    disp(f, "TSS %d" % l, [("Comprimento da laje", l), ("Largura da laje", 50), ("Espessura da laje", 21), ("Base", 15), ("Rampa", 84)],
         [(ESC, esc), (C20, c20), (C25, c25), (FORMA, fo), (ACO, aco)],
         [{"material": "concrete", "secao": rr(base)}, {"material": "concrete", "secao": rr([(-x, z) for x, z in base[::-1]])}, {"material": "concrete", "secao": rr([(-m, 0), (m, 0), (m, 21), (-m, 21)])}],
         (0, 0), l * 21 / 1e4, c25, nota=f["nota"] + " Adaptável em: " + para + ".")

# ------------------------------------------------------------------ Meios-fios (álbum: acostamento à direita)
def arco(cx, cz, raio, de, ate, n=8):
    return [(cx + raio * math.sin(math.radians(de + (ate - de) * k / n)), cz + raio * math.cos(math.radians(de + (ate - de) * k / n))) for k in range(n + 1)]


def topo(x, alt, raio, ang):
    return arco(x, alt - raio, raio, 0, ang)


MFC = {
    "01": ([(0, 0), (0, 30)] + topo(6, 30, 5, 76) + [(15, 10), (65, 15), (65, 0)], 15, [("Largura", 65), ("Altura", 30), ("Largura do meio-fio", 15), ("Espelho", 20), ("Raio", 5)], (15, 10)),
    "02": ([(0, 0), (0, 17)] + topo(9, 17, 3, 60) + [(15, 10), (65, 15), (65, 0)], 15, [("Largura", 65), ("Altura", 17), ("Largura do meio-fio", 15), ("Espelho", 7), ("Raio", 3)], (15, 10)),
    "03": ([(0, 0), (0, 25)] + topo(7, 25, 3, 79) + [(12, 10), (25, 12), (25, 0)], 12, [("Largura", 25), ("Altura", 25), ("Largura do meio-fio", 12), ("Espelho", 15), ("Raio", 3)], (12, 10)),
    "04": ([(0, 0), (0, 14)] + topo(8, 14, 3, 79) + [(12, 10), (25, 12), (25, 0)], 12, [("Largura", 25), ("Altura", 14), ("Largura do meio-fio", 12), ("Espelho", 4), ("Raio", 3)], (12, 10)),
    "05": ([(0, 0), (0, 30)] + topo(5, 30, 5, 79) + [(12, 15), (12, 0)], 15, [("Largura", 12), ("Altura", 30), ("Espelho", 15), ("Raio", 5)], (12, 15)),
    "06": ([(0, 0), (0, 19)] + topo(8, 19, 3, 76) + [(12, 15), (12, 0)], 15, [("Largura", 12), ("Altura", 19), ("Espelho", 4), ("Raio", 3)], (12, 15)),
    "07": ([(0, 0), (0, 25)] + topo(5, 25, 5, 45) + arco(9.5, 12, 8, 45, 90) + [(17.5, 0)], 15, [("Largura", 17.5), ("Altura", 25), ("Espelho", 10), ("Raio superior", 5), ("Raio inferior", 8)], (17.5, 15)),
    "08": ([(0, 0), (0, 32)] + topo(8, 32, 5, 53) + arco(22, 7, 8, 53, 90) + [(30, 0)], 7, [("Largura", 30), ("Altura", 32), ("Espelho", 25), ("Raio superior", 5), ("Raio inferior", 8)], (30, 7)),
}
f = familia("MFC", "Meio-fio de concreto", "Meios-fios", "1.10",
            nota="O ponto desenhado é a borda do acostamento e o meio-fio fica à direita do sentido do desenho; use Espelhar para o outro lado. Consumos do método convencional; na extrusão não há fôrma nem argamassa e no pré-moldado muda a argamassa.")
for n, esc, conc, fo, pre in (("01", 0.0975, 0.1025, 0.7356, 0.0010), ("02", 0.0975, 0.0866, 0.4513, 0.0009), ("03", 0.03, 0.042, 0.5615, 0.0004), ("04", 0.03, 0.0309, 0.3292, 0.0003),
                              ("05", 0.018, 0.0334, 0.5141, 0.0003), ("06", 0.018, 0.0225, 0.2701, 0.0002), ("07", 0.0263, 0.0386, 0.4499, 0.0004), ("08", 0.021, 0.0721, 0.725, 0.0007)):
    p, nivel, med, fundo = MFC[n]
    w = max(x for x, _ in p)
    sec = [(w - x, z - nivel) for x, z in p]
    disp(f, "MFC " + n, med, [(ESC, esc), (C20, conc), (FORMA, fo), (ARG, 0.0001)], [{"material": "concrete", "secao": rr(sec)}], (w - fundo[0], fundo[1] - nivel), area(p) / 1e4, conc,
         desenho="1.10" if n < "05" else "1.11", nota=f["nota"] + " Argamassa do pré-moldado: %s m³/m." % ("%.4f" % pre).replace(".", ","))


# ------------------------------------------------------------------ Peças de dispositivos por unidade
def plano(poli, z0, z1, mat="concrete"):
    """Prisma de planta poli; z0 e z1 são números ou funções (x, y) -> z."""
    g = lambda z: z if callable(z) else (lambda x, y: z)
    if sum(poli[i][0] * poli[(i + 1) % len(poli)][1] - poli[(i + 1) % len(poli)][0] * poli[i][1] for i in range(len(poli))) < 0:
        poli = poli[::-1]
    return {"material": mat, "base": rr([(x, y, g(z0)(x, y)) for x, y in poli]), "topo": rr([(x, y, g(z1)(x, y)) for x, y in poli])}


def ret(x0, x1, y0, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def volume(p):
    v = 0.0
    b, t = p["base"], p["topo"]
    for i in range(1, len(b) - 1):
        a = ((b[i][0] - b[0][0]) * (b[i + 1][1] - b[0][1]) - (b[i + 1][0] - b[0][0]) * (b[i][1] - b[0][1])) / 2
        v += a * sum(t[k][2] - b[k][2] for k in (0, i, i + 1)) / 3
    return v / 1e6


def reflete(p):  # espelha em x
    m = lambda pts: [[r(-q[0]), q[1], q[2]] for q in pts][::-1]
    return {"material": p["material"], "base": m(p["base"]), "topo": m(p["topo"])}


# Entradas d'água. x no sentido do fluxo; a saída fica à direita (y negativo); origem na borda do acostamento, no eixo da descida.
def entrada_mf(ponto_baixo, a, b, c, e, g, ini, fim):
    i = 0.20  # álbum: 15 a 20 %
    chao = lambda x, y: i * y  # y negativo = desce para a saída
    lado = []
    x0, x1 = -b / 2 - a - g, -b / 2           # início do meio-fio e canto interno da saída
    laje = [(x0, 0), (-x0 if ponto_baixo else b / 2, 0), (b / 2, -e), (x1, -e)]
    m = e / (x1 - x0)
    v = a * math.hypot(1, m)                  # a espessura "a" medida na vertical da planta
    lado.append(plano([(x0, 0), (x1, -e), (x1 - a, -e), (x1 - a, -m * (x1 - a - x0) - v), (x0, -v)], lambda x, y: chao(x, y) - 10,
                      lambda x, y: chao(x, y) + ini + (fim - ini) * (x - x0) / (x1 - x0)))
    pecas = [plano(laje, lambda x, y: chao(x, y) - 10, chao)] + lado
    if ponto_baixo:
        pecas.append(reflete(lado[0]))
    else:
        pecas.append(plano(ret(b / 2, b / 2 + a, -e, -a), lambda x, y: chao(x, y) - 10, lambda x, y: chao(x, y) + ini + (fim - ini) * (-y - a) / (e - a)))
    return pecas


NOTA_EDA = "Origem na borda do acostamento, no eixo da descida; a água segue a direção e sai à direita (Espelhar inverte). "
for pb in (False, True):
    f = familia("EDA-MF " + ("B" if pb else "A"), "Entrada para descida d'água em %s, para meio-fio" % ("ponto baixo" if pb else "greide contínuo"), "Entradas d'água", "1.12 (b)" if pb else "1.12 (a)", "ponto",
                NOTA_EDA + "Laje desenhada a 20 % (álbum: 15 a 20 %). O álbum deixa variável a altura da barreira junto à descida: ela foi ajustada ao volume de concreto do quadro.")
    for n, mf, dag, conc, fo in ((1, "MFC 03", "DAR 40-20", 0.2746 if pb else 0.1791, 1.8172 if pb else 1.2862), (2, "MFC 05", "DAR 40-20", 0.2853 if pb else 0.1867, 1.9712 if pb else 1.3952),
                                 (3, "MFC 03", "DAR 60-30", 0.2354 if pb else 0.1593, 1.7956 if pb else 1.2596), (4, "MFC 05", "DAR 60-30", 0.2434 if pb else 0.165, 1.9296 if pb else 1.3536),
                                 (5, "MFC 03", "DAD 60-36", 0.2531 if pb else 0.1717, 2.0904 if pb else 1.4664), (6, "MFC 05", "DAD 60-36", 0.2611 if pb else 0.1774, 2.2244 if pb else 1.5604)):
        a, b, c, d, e, g = (14, 40, 68, 154, 76, 138) if n < 3 else (12, 60, 84, 134, 66, 120)
        esc, api = ((0.1939, 1.9387) if n < 3 else (0.1623, 1.6226)) if pb else ((0.1211, 1.2107) if n < 3 else (0.1081, 1.0807))
        ini = 13 if mf == "MFC 03" else 15  # altura do meio-fio acima do acostamento
        lo, hi = 5.0, 80.0
        for _ in range(50):
            fim = (lo + hi) / 2
            pecas = entrada_mf(pb, a, b, c, e, g, ini, fim)
            lo, hi = (fim, hi) if sum(map(volume, pecas)) < conc else (lo, fim)
        med = [("a", a), ("b", b), ("c", c), ("d", d), ("e", e)] + ([("f", g), ("g", 344 if n < 3 else 324)] if pb else [("f", e - a + (2 if n < 3 else 0)), ("g", g), ("h", a + b), ("i", 192)])
        disp(f, "EDA %02d %s" % (n, "B" if pb else "A"), med, [(ESC, esc), (API, api), (FORMA, fo), (C20, conc)], pecas, (0, 0), sum(map(volume, pecas)), conc,
             nota=f["nota"] + " Adaptável em: %s e %s. Altura da barreira junto à descida: %.0f cm." % (mf, dag, fim))


def entrada_sarjeta(pb, a, b, d):
    """1.13: laje a 25 % na largura da sarjeta, degrau de 20 e laje de 12 no talude 2V:3H, com barreiras de 12."""
    cos = 3 / math.sqrt(13)
    zb = -0.25 * b
    alto = lambda x, y: 0.25 * y
    laje = lambda x, y: zb - 20 + (y + b) * 2 / 3          # face da laje no talude (y negativo)
    fundo = lambda x, y: laje(x, y) - 12 / cos
    barr = lambda x, y: min(zb + d, laje(x, y) + a / cos)  # topo da barreira
    fim = -b - 176
    esq = -30.0                                            # face interna esquerda da saída
    xa, xb = esq - 114, esq - 264                          # começo do arco e da entrada
    ci, yc = esq - 150, fim                                # centro do arco R = 150
    t0 = math.atan2((-b - 30) - yc, xa - ci)
    ang = [t0 * (1 - k / 10) for k in range(11)]
    dentro = [(ci + 150 * math.cos(t), yc + 150 * math.sin(t)) for t in ang]
    fora = [(ci + 138 * math.cos(t), yc + 138 * math.sin(t)) for t in ang]
    esquerdo = []
    # Barreira ao lado da sarjeta (reta) e trecho de laje atrás dela.
    ini_d, ini_f = (xb, -b - 12), (xb, -b - 24)
    esquerdo.append(plano([ini_f, fora[0], dentro[0], ini_d], zb - 8, zb + d))
    esquerdo.append(plano([ini_d, dentro[0], (dentro[0][0], -b), (xb, -b)], zb - 8, zb))
    for k in range(10):
        esquerdo.append(plano([fora[k], fora[k + 1], dentro[k + 1], dentro[k]], fundo, barr))
    direita = -xb if pb else 42.0
    pecas = [plano([(xb, 0), (direita, 0), (direita, -b), (xb, -b)], lambda x, y: alto(x, y) - 8, alto)] + esquerdo
    # Laje no talude, só entre as faces internas das barreiras.
    borda = [(xa, -b)] + dentro
    if pb:
        pecas += [reflete(p) for p in esquerdo]
        pecas.append(plano(borda + [(-x, y) for x, y in borda[::-1]], fundo, laje))
        meia = 42.0
    else:
        pecas.append(plano(borda + [(30, fim), (30, -b)], fundo, laje))
        pecas.append(plano(ret(30, 42, -b - 16, -b), fundo, zb + d))
        pecas.append(plano(ret(30, 42, fim, -b - 16), fundo, barr))
        meia = 42.0
    pecas.append(plano(ret(xa, -xa if pb else 42, -b, -b + 12), zb - 20 - 12 / cos, lambda x, y: alto(x, y) - 8))   # degrau
    pecas.append(plano(ret(-42, meia, fim, fim + 20), fundo(0, fim + 20) - 50, fundo))                             # dente final
    return pecas


for pb in (False, True):
    f = familia("EDA-SJ " + ("B" if pb else "A"), "Entrada para descida d'água em %s, para sarjeta" % ("ponto baixo" if pb else "greide contínuo"), "Entradas d'água", "1.13 (b)" if pb else "1.13 (a)", "ponto",
                NOTA_EDA + "Talude desenhado em 2V:3H; o álbum deixa a inclinação variável.")
    A = {7: (0.911, 5.385, 4.3748, 0.8822), 8: (0.9201, 5.4987, 4.3748, 0.8913), 9: (0.9479, 5.845, 4.3748, 0.919), 10: (0.9534, 5.9143, 4.3748, 0.9246), 11: (0.9659, 6.0713, 4.3748, 0.9371),
         12: (1.4931, 5.385, 6.7711, 1.0247), 13: (1.5022, 5.4987, 6.7711, 1.0338), 14: (1.5299, 5.845, 6.7711, 1.0615), 15: (1.5355, 5.9143, 6.7711, 1.0671), 16: (1.548, 6.0713, 6.7711, 1.0796)}
    B = {7: (1.3125, 8.4238, 5.5576, 1.2665), 8: (1.3284, 8.6225, 5.5576, 1.2824), 9: (1.3768, 9.2275, 5.5576, 1.3308), 10: (1.3865, 9.3486, 5.5576, 1.3405), 11: (1.4084, 9.6227, 5.5576, 1.3624),
         12: (2.1208, 8.4238, 8.6101, 1.4501), 13: (2.1367, 8.6225, 8.6101, 1.466), 14: (2.1851, 9.2275, 8.6101, 1.5144), 15: (2.1948, 9.3486, 8.6101, 1.5241), 16: (2.2167, 9.6227, 8.6101, 1.546)}
    para = [("STC 73-15 e STC 80-15", 65, 15), ("STC 80-17", 68, 17), ("STC 88-20", 80, 20), ("STC 100-20", 80, 20), ("STC 100-21", 86, 21)]
    for n in range(7, 17):
        onde, b, e = para[(n - 7) % 5]
        a, c = (30, 10) if n < 12 else (50, 30)
        esc, api, fo, conc = (B if pb else A)[n]
        pecas = entrada_sarjeta(pb, a, b, c)
        disp(f, "EDA %02d %s" % (n, "B" if pb else "A"), [("a", a), ("b", b), ("c", c), ("d", c)] + ([("e", e)] if pb else []) + [("Comprimento", 588 if pb else 336), ("Largura da saída", 60)],
             [(ESC, esc), (API, api), (FORMA, fo), (C20, conc)], pecas, (0, 0), sum(map(volume, pecas)), conc, nota=f["nota"] + " Adaptável em: " + onde + ".")

# ------------------------------------------------------------------ Descidas d'água
f = familia("DAR", "Descida d'água tipo rápido", "Descidas d'água", "1.14", nota="Para aterros de até 5 m de altura. Desenhe de cima para baixo ou ao contrário, no eixo e no terreno do talude: a borda fica 10 cm acima dele. Blocos de ancoragem a cada 200 cm e nas pontas.")
meio = lambda raio: [(raio * math.cos(math.pi + math.pi * k / 16), 10 + raio * math.sin(math.pi + math.pi * k / 16)) for k in range(17)]
berco = [(-34, 10), (-34, -24), (34, -24), (34, 10)] + meio(26)[::-1]
disp(f, "DAR 40-20", [("Diâmetro da canaleta", 40), ("Espessura da canaleta", 6), ("Largura", 68), ("Altura", 34), ("Altura do bloco", 30), ("Espessura do bloco", 12)],
     [(ESC, 0.1771), (API, 0.68), (FORMA, 0.68), (C20, 0.1389), ("Canaleta pré-moldada Ø 40 cm (m)", 1.0), (ARG, 0.0004)],
     [{"material": "concrete", "secao": rr(berco)}, {"material": "concrete", "secao": rr(meio(20) + meio(26)[::-1])},
      {"material": "concrete", "ancoras": {"largura": 68, "passo": 200, "espessura": 12, "altura": 30, "fundo": -24}}], (0, -10),
     area(berco) / 1e4 + 0.68 * 0.12 * 0.3 / 2, 0.1389, normal=True, nota=f["nota"] + " Capacidade de vazão: 0,064 m³/s.")
u = [(-42, 10), (-42, -32), (42, -32), (42, 10), (30, 10), (30, -20), (-30, -20), (-30, 10)]
disp(f, "DAR 60-30", [("Largura interna", 60), ("Altura interna", 30), ("Espessura", 12), ("Largura", 84), ("Altura", 42), ("Altura do bloco", 30), ("Espessura do bloco", 12)],
     [(ESC, 0.2019), (API, 0.84), (FORMA, 1.44), (C20, 0.1901), (ACO, 11.5628)],
     [{"material": "concrete", "secao": rr(u)}, {"material": "concrete", "ancoras": {"largura": 84, "passo": 200, "espessura": 12, "altura": 30, "fundo": -32}}], (0, -20),
     area(u) / 1e4 + 0.84 * 0.12 * 0.3 / 2, 0.1901, normal=True, desenho="1.15", nota=f["nota"] + " Capacidade de vazão: 0,2784 m³/s.")


def degraus(f, cod, a, b, piso, passo, inicio, q, vazao, para=""):
    cos = piso / math.hypot(piso, 40)
    fundo = 20 - b / cos
    w = a / 2
    sec = [(-w - 12, 20), (-w - 12, fundo - 15), (w + 12, fundo - 15), (w + 12, 20), (w, 20), (w, fundo), (-w, fundo), (-w, 20)]
    # Volume por metro no talude do álbum: laje em degraus, paredes e um bloco a cada passo.
    por = math.hypot(piso, 40)
    vol = ((piso + 40) * 15 * (a + 24) + 24 * (piso * 40 / 2 + b * por)) / por / 1e4 + 15 * 30 * (a + 24) / (passo / cos) / 1e4
    disp(f, cod, [("a", a), ("b", b), ("Piso", piso), ("Espelho", 40), ("Espessura da parede", 12), ("Espessura da laje", 15)], q,
         [{"material": "concrete", "secao": rr(sec), "degraus": {"a": a, "b": b, "parede": 12, "laje": 15, "espelho": 40, "borda": 20, "passo": passo, "bloco": 30, "inicio": inicio, "fim": 55}}],
         (0, fundo), vol, dict(q)[C20], nota=f["nota"] + " Capacidade de vazão: %s m³/s." % ("%.4f" % vazao).replace(".", ",") + (" Adaptável em: %s." % para if para else ""))


NOTA_DEG = "Desenhe no eixo, no terreno do talude. O espelho é o do álbum (40 cm); quando o talude não tem a inclinação do desenho, o piso muda para acompanhar o terreno. Os consumos por metro são os do álbum, para 4 m de altura."
f = familia("DCD", "Descida d'água de corte em degraus", "Descidas d'água", "1.17 (a) e (b)", nota=NOTA_DEG)
for a, b, v, *q in ((40, 40, 0.2909, 0.3538, 0.4525, 2.7929, 18.7451, 0.2716), (60, 30, 0.4848, 0.3832, 0.5940, 2.5439, 19.9270, 0.2950), (80, 40, 0.8397, 0.5749, 0.7354, 3.0757, 23.9614, 0.3645), (100, 50, 1.5344, 0.8049, 0.8768, 3.6059, 27.0762, 0.4338)):
    degraus(f, "DCD %d-%d" % (a, b), a, b, 40, 200, 0, list(zip((ESC, API, FORMA, ACO, C20), q)), v)
f = familia("DAD", "Descida d'água de aterro em degraus", "Descidas d'água", "1.18 (a) e (b)", nota=NOTA_DEG)
for a, b, v, esc, api, fo, aco, conc, para in (
        (60, 36, 0.5361, 0.4716, 0.6801, 2.8748, 20.9752, 0.3258, "EDA"), (110, 26, 0.4343, 0.6183, 1.0849, 2.7747, 26.3350, 0.4210, "BSTC 60"), (125, 30, 0.88, 0.7471, 1.2063, 3.0246, 28.7329, 0.4663, "BSTC 80"),
        (170, 35, 1.53, 1.0698, 1.5706, 3.4945, 34.4924, 0.5856, "BSTC 100"), (200, 40, 2.42, 1.3472, 1.8135, 3.8744, 40.1194, 0.6691, "BSTC 120"), (240, 54, 4.22, 1.9574, 2.1373, 4.6743, 45.9803, 0.7981, "BSTC 150"),
        (320, 35, 3.07, 1.8969, 2.7850, 4.3941, 54.3040, 0.9432, "BDTC 100"), (370, 45, 4.84, 2.5667, 3.1898, 5.0939, 61.6559, 1.0864, "BDTC 120"), (435, 55, 8.45, 3.4491, 3.7160, 5.8837, 71.3384, 1.2653, "BDTC 150"),
        (470, 35, 4.7, 2.7241, 3.9994, 5.2936, 73.0165, 1.3007, "BTTC 100 e BSCC 150 x 150"), (608, 50, 9.64, 4.4331, 5.1166, 6.7212, 92.5839, 1.6657, "BSCC 200 x 200")):
    degraus(f, "DAD %d-%d" % (a, b), a, b, 60, 240, 40, [(ESC, esc), (API, api), (FORMA, fo), (ACO, aco), (C20, conc)], v, para)

# ------------------------------------------------------------------ Dissipadores (x = sentido da água; origem na chegada, no eixo)
PED, FIX, LAJE = "Pedra de mão (m³)", "Concreto fck ≥ 20 MPa, fixação das pedras (m³)", "Concreto fck ≥ 20 MPa, laje e paredes (m³)"
NOTA_DIS = "Origem no ponto de encaixe, no eixo, no nível do terreno. As pedras são ilustrativas (Ø 15 a 25 cm); o volume é o do álbum. "


def paredes(comp, m1, m2, esp, fim, z0, z1):
    """Duas paredes que abrem de m1 a m2 (meias larguras internas) e a parede do fundo."""
    dy = esp * math.hypot(comp, m2 - m1) / comp
    k = (m2 - m1) / comp
    ext = lambda x: m1 + k * x
    w = [(0, m1), (comp, m2), (comp + fim, ext(comp + fim) + dy), (0, m1 + dy)]
    if fim:
        w = [(0, m1), (comp, m2), (comp, m2 + dy), (0, m1 + dy)]
    p = [plano(w, z0, z1), plano([(x, -y) for x, y in w], z0, z1)]
    if fim:
        e = ext(comp + fim) + dy
        p.append(plano([(comp, -m2 - dy), (comp + fim, -e), (comp + fim, e), (comp, m2 + dy)], z0, z1))
    return p, dy, ext(comp + fim) + dy


def pedras(comp, m1, m2, alt, terreno_fix):
    """Laje de fixação (10) com as pedras."""
    area_int = [(0, -m1), (comp, -m2), (comp, m2), (0, m1)]
    z = terreno_fix
    return [plano(area_int, z, z + 10), {"material": "stone", "pedras": rr(area_int), "z": [z, z + alt]}]


f = familia("DES", "Dissipador de energia para sarjeta e valeta", "Dissipadores", "1.19", "ponto", NOTA_DIS + "Velocidade máxima a montante: 4,5 m/s.")
for l1, l2, comp, esc, api, ped, fo, fix, laje, para in (
        (160, 480, 320, 2.2890, 11.4450, 0.8427, 6.9276, 0.6244, 1.0119, "VPCC 160-30"), (150, 450, 300, 1.9928, 9.9638, 0.7277, 6.5310, 0.5404, 0.8960, "STC 150-30 e STC 150-32"),
        (125, 375, 250, 1.4110, 7.0549, 0.5075, 5.4659, 0.3766, 0.6597, "STC 125-25 e STC 125-27"), (120, 360, 240, 1.3348, 6.6738, 0.4757, 5.2287, 0.3572, 0.6258, "VPCC 120-30"),
        (108, 324, 216, 1.0725, 5.3623, 0.3765, 4.7416, 0.2834, 0.5190, "STC 108-25"), (100, 300, 200, 0.9292, 4.6458, 0.3211, 4.4007, 0.2445, 0.4584, "STC 100-20 e STC 100-21"),
        (90, 270, 180, 0.7939, 3.9694, 0.2756, 3.9303, 0.2068, 0.3966, "SZC 90-30"), (88, 264, 176, 0.7334, 3.6671, 0.2537, 3.8893, 0.1885, 0.3742, "STC 88-20"),
        (80, 240, 160, 0.6157, 3.0786, 0.2001, 3.5483, 0.1610, 0.3225, "STC 80-15 e STC 80-17"), (73, 219, 146, 0.5211, 2.6056, 0.1765, 3.2499, 0.1301, 0.2803, "STC 73-15"),
        (60, 180, 120, 0.3856, 1.9279, 0.1228, 2.6515, 0.0968, 0.2145, "SZC 60-20")):
    w, dy, e = paredes(comp, l1 / 2, l2 / 2, 7, 7, -13, 12)
    lj = plano([(0, -l1 / 2 - dy), (comp + 7, -e), (comp + 7, e), (0, l1 / 2 + dy)], -20, -13)
    disp(f, "DES %d-%d" % (l1, l2), [("Comprimento", comp), ("L1", l1), ("L2", l2), ("Espessura das paredes", 7), ("Altura total", 32)],
         [(ESC, esc), (API, api), (PED, ped), (FORMA, fo), (FIX, fix), (LAJE, laje)], [lj] + w + pedras(comp, l1 / 2, l2 / 2, 22, -13), (0, -3), sum(map(volume, [lj] + w)), laje, nota=f["nota"] + " Adaptável em: " + para + ".")
f = familia("DEB", "Dissipador de energia para bueiro tubular", "Dissipadores", "1.20", "ponto", NOTA_DIS + "Fica depois da boca normal do bueiro (não desenhada). Velocidade máxima a montante: 4,5 m/s.")
for comp, larg, esc, api, fo, ped, fix, laje, para in (
        (180, 263, 1.0874, 5.4370, 4.3680, 0.3748, 0.2794, 0.7195, "BSTC 60"), (240, 316, 1.6925, 8.4623, 5.4066, 0.5967, 0.4491, 1.0652, "BSTC 80"), (300, 366, 2.4071, 12.0353, 6.4278, 0.8681, 0.6489, 1.4651, "BSTC 100"),
        (360, 414, 3.2235, 16.1176, 7.4327, 1.1815, 0.8784, 1.9152, "BSTC 120"), (450, 551, 5.2652, 26.3260, 9.3360, 1.9787, 1.4559, 3.0153, "BSTC 150"), (300, 511, 3.3061, 16.5303, 7.2978, 1.2193, 0.9027, 1.9509, "BDTC 100"),
        (360, 584, 4.4788, 22.3939, 8.4517, 1.6713, 1.2359, 2.5853, "BDTC 120"), (450, 746, 7.0592, 35.2960, 10.5060, 2.6746, 1.9726, 3.9611, "BDTC 150"), (300, 666, 4.2671, 21.3353, 8.2278, 1.5940, 1.1737, 2.4701, "BTTC 100"),
        (360, 754, 5.7395, 28.6976, 9.4717, 2.1629, 1.5946, 3.2582, "BTTC 120"), (450, 956, 8.9912, 44.9560, 11.7660, 3.4341, 2.5252, 4.9796, "BTTC 150")):
    m = larg / 2
    con = [plano(ret(0, comp + 10, -m - 10, m + 10), -20, -10), plano(ret(0, comp + 10, m, m + 10), -10, 15), plano(ret(0, comp + 10, -m - 10, -m), -10, 15), plano(ret(comp, comp + 10, -m, m), -10, 15),
           plano(ret(-30, 0, m, m + 10), -20, 15), plano(ret(-30, 0, -m - 10, -m), -20, 15)]
    disp(f, "DEB %d-%d" % (comp, larg), [("Comprimento", comp), ("Largura", larg), ("Espessura", 10), ("Altura total", 35)], [(ESC, esc), (API, api), (FORMA, fo), (PED, ped), (FIX, fix), (LAJE, laje)],
         con + pedras(comp, m, m, 22, -10), (0, 0), sum(map(volume, con)), laje, nota=f["nota"] + " Adaptável em: " + para + ".")
f = familia("DED A", "Dissipador de energia para descida d'água, com pedra de mão", "Dissipadores", "1.21 (a)", "ponto", NOTA_DIS + "Velocidade máxima a montante: 5,5 m/s.")
for n, para, comp, l1, l2, esc, api, fo, ped, fix, laje in (
        (1, "DAR 60-30", 200, 60, 180, 0.6237, 3.1184, 3.8767, 0.1842, 0.1438, 0.4914), (2, "DAR 40-20", 150, 40, 120, 0.3350, 1.6748, 2.7794, 0.0992, 0.0777, 0.2637), (3, "DAD 60-36", 200, 60, 180, 0.6219, 3.1093, 3.8767, 0.1842, 0.1438, 0.4882),
        (4, "DAD 110-26", 220, 110, 220, 0.8843, 4.4215, 4.3225, 0.2833, 0.2154, 0.6400), (5, "DAD 125-30", 280, 125, 250, 1.2431, 6.2154, 5.2189, 0.4143, 0.3103, 0.8629), (6, "DAD 170-35", 300, 170, 340, 1.7532, 8.7662, 6.0694, 0.6067, 0.4511, 1.1557),
        (7, "DAD 200-40", 340, 200, 400, 2.2957, 11.4786, 6.9426, 0.8067, 0.6020, 1.4675), (8, "DAD 240-54", 380, 240, 480, 3.0290, 15.1448, 7.9561, 1.0865, 0.8053, 1.8807), (9, "DAD 320-35", 315, 320, 640, 3.3282, 16.6409, 8.4178, 1.2034, 0.8887, 2.0443),
        (10, "DAD 370-45", 350, 370, 740, 4.2296, 21.1480, 9.5302, 1.5485, 1.1415, 2.5456), (11, "DAD 435-55", 385, 435, 870, 5.4173, 27.0863, 10.8741, 2.0024, 1.4757, 3.1999), (12, "DAD 470-35", 320, 470, 940, 4.8982, 24.4911, 10.7924, 1.7941, 1.3267, 2.9319),
        (13, "DAD 608-50", 370, 608, 940, 6.1165, 30.5824, 10.8283, 2.2839, 1.6813, 3.5443)):
    w, dy, e = paredes(comp, l1 / 2, l2 / 2, 12, 10, -10, 15)
    lj = plano([(0, -l1 / 2 - dy), (comp + 10, -e), (comp + 10, e), (0, l1 / 2 + dy)], -20, -10)
    disp(f, "DED %02d A" % n, [("Comprimento", comp), ("L1", l1), ("L2", l2), ("Espessura das paredes", 12), ("Altura total", 35)], [(ESC, esc), (API, api), (FORMA, fo), (PED, ped), (FIX, fix), (LAJE, laje)],
         [lj] + w + pedras(comp, l1 / 2, l2 / 2, 22, -10), (0, 0), sum(map(volume, [lj] + w)), laje,
         nota=f["nota"] + " Adaptável em: " + para + "." + (" O volume de concreto do quadro é menor que o das cotas do desenho (paredes de 12)." if n == 2 else ""))


def com_blocos(comp, boca, l2, esp, alt, laje, mis, sol, solh, dente, x1, x2, n1, n2, bl, bbase, balt, toco):
    m1, m2 = boca / 2 + 12, l2 / 2   # a parede nasce na face externa da descida (paredes de 12)
    w, dy, e = paredes(comp, m1, m2, esp, 0, 0, alt)
    p = [plano([(0, -m1 - dy), (comp, -e), (comp, e), (0, m1 + dy)], -laje, 0)] + w
    k = (m2 - m1) / comp
    my = mis * math.hypot(comp, m2 - m1) / comp
    s = comp - sol
    for sg in (1, -1):  # mísulas ao pé das paredes e tocos que abraçam a descida
        q = [(0, sg * (m1 - my)), (s, sg * (m1 + k * s - my)), (comp, sg * m2), (0, sg * m1)]
        t = plano(q, 0, 0)
        t["topo"] = [[a, b, mis if abs(abs(b) - (m1 + k * a)) < 1e-2 else 0] for a, b, _ in t["topo"]]
        p.append(t)
        p.append(plano(ret(-toco, 0, *sorted((sg * m1, sg * (m1 + dy)))), -laje, alt))
    p.append(plano([(s, -(m1 + k * s - my)), (comp, -m2), (comp, m2), (s, m1 + k * s - my)], 0, lambda x, y: solh * (x - s) / sol))  # soleira
    for x in (0, comp - 12):  # blocos de ancoragem
        a, b = m1 + dy + k * x, m1 + dy + k * (x + 12)
        p.append(plano([(x, -a), (x + 12, -b), (x + 12, b), (x, a)], -laje - dente, -laje))
    for x, n in ((x1, n1), (x2, n2)):
        for i in range(n):
            y = (i - (n - 1) / 2) * 2 * bl
            q = ret(x, x + bbase, y - bl / 2, y + bl / 2)
            t = plano(q, 0, balt)
            t["topo"] = [[r(min(a, x + 10)), b, c] for a, b, c in t["topo"]]
            p.append(t)
    return p


f = familia("DED B", "Dissipador de energia para descida d'água, com blocos de concreto", "Dissipadores", "1.21 (b)", "ponto", "Origem no ponto de encaixe, no eixo, no nível do fundo do dissipador (o terreno do álbum). Velocidade máxima a montante: 7,5 m/s.")
for n, para, C, L1, L2, a, b, h, n1, n2, esc, api, fo, conc, aco in ((1, "DAR 60-30", 130, 60, 180, 28, 21, 40, 4, 5, 0.2834, 2.0776, 4.5779, 0.4777, 3.9249), (2, "DAR 40-20", 120, 40, 120, 20, 19, 30, 3, 4, 0.2016, 1.4515, 3.2839, 0.3371, 3.0527)):
    p = com_blocos(C, L1, L2, 12, h, 10, 10, 20, 10, 20, a, a + 43, n1, n2, 11, 18, 15, 12)
    disp(f, "DED %02d B" % n, [("C", C), ("L1", L1), ("L2", L2), ("a", a), ("b", b), ("h", h), ("Blocos na 1ª fileira (un)", n1), ("Blocos na 2ª fileira (un)", n2)], [(ESC, esc), (API, api), (FORMA, fo), (C20, conc), (ACO, aco)], p, (0, 0),
         sum(map(volume, p)), conc, nota=f["nota"] + " Adaptável em: " + para + ".")
for n, para, a, b, c, d, e, ff, g, h, i, j, k, n1, n2, esc, api, fo, conc, aco in (
        (3, "DAD 60-36", 60, 180, 175, 15, 18, 15, 42, 15, 30, 37, 42, 3, 4, 0.5130, 2.8984, 6.2714, 0.8552, 50.7204), (4, "DAD 110-26", 110, 220, 165, 15, 18, 15, 48, 15, 35, 43, 21, 4, 5, 0.6201, 3.4689, 7.0275, 0.9947, 58.2979),
        (5, "DAD 125-30", 125, 250, 230, 15, 24, 20, 65, 20, 47, 58, 37, 5, 6, 0.9115, 5.3400, 11.3828, 1.5963, 84.9232), (6, "DAD 170-35", 170, 340, 250, 15, 24, 20, 69, 20, 50, 62, 50, 7, 8, 1.2684, 7.5015, 13.8953, 2.0957, 106.9947),
        (7, "DAD 200-40", 200, 400, 310, 25, 36, 30, 90, 25, 74, 81, 33, 5, 6, 1.7674, 10.6842, 21.0002, 3.1704, 143.6620), (8, "DAD 240-54", 240, 480, 425, 30, 48, 40, 122, 35, 99, 110, 50, 5, 6, 2.7689, 17.1696, 35.1155, 5.4580, 226.7098),
        (9, "DAD 320-35", 320, 640, 270, 20, 30, 25, 78, 25, 65, 70, 25, 9, 12, 2.3906, 14.2534, 22.3252, 3.7961, 167.3300), (10, "DAD 370-45", 370, 740, 325, 25, 36, 30, 94, 30, 77, 84, 32, 9, 11, 3.2149, 19.5130, 30.3130, 5.3384, 218.3888),
        (11, "DAD 435-55", 435, 870, 405, 30, 48, 40, 120, 40, 96, 105, 28, 9, 11, 4.5848, 28.3303, 46.4022, 8.3906, 313.6971), (12, "DAD 470-35", 470, 940, 280, 20, 30, 25, 80, 25, 66, 72, 32, 14, 18, 3.5386, 21.1739, 29.7430, 5.3842, 235.3407),
        (13, "DAD 608-50", 608, 940, 360, 30, 42, 35, 118, 35, 93, 93, 20, 11, 13, 4.8204, 29.5160, 43.1596, 8.1009, 319.0199)):
    p = com_blocos(c, a, b, 15, g, 15, 15, 2 * h, h, 20, i, i + e + j, n1, n2, d, e, ff, 15)
    disp(f, "DED %02d B" % n, list(zip("abcdefghijk", (a, b, c, d, e, ff, g, h, i, j, k))) + [("Blocos na 1ª fileira (un)", n1), ("Blocos na 2ª fileira (un)", n2)], [(ESC, esc), (API, api), (FORMA, fo), (C20, conc), (ACO, aco)], p, (0, 0),
         sum(map(volume, p)), conc, desenho="1.21 (c) a (f)", nota=f["nota"] + " Adaptável em: " + para + ".")

# ------------------------------------------------------------------ Caixas coletoras de sarjeta
CCS = {(200, 60): (14.82, 0.2688, 19.9304, 112.161, 2.2760, 2.2935), (200, 80): (14.82, 0.2688, 19.7984, 112.161, 2.2320, 2.2495),
       (250, 60): (18.525, 0.3938, 25.2304, 137.2294, 2.8060, 2.8235), (250, 80): (18.525, 0.3938, 25.0984, 137.2294, 2.7620, 2.7795), (250, 100): (18.525, 0.3938, 24.9288, 137.2294, 2.7054, 2.7229), (250, 120): (20.8, 0.4935, 28.0814, 154.6048, 3.0458, 3.0682),
       (300, 60): (22.23, 0.3938, 30.5304, 162.2978, 3.3360, 3.3535), (300, 80): (22.23, 0.3938, 30.3984, 162.2978, 3.2920, 3.3095), (300, 100): (22.23, 0.3938, 30.2288, 162.2978, 3.2354, 3.2529), (300, 120): (24.96, 0.4935, 34.0814, 182.5544, 3.6458, 3.6682),
       (350, 60): (25.935, 0.3938, 35.8304, 183.4266, 3.8660, 3.8835), (350, 80): (25.935, 0.3938, 35.6984, 183.4266, 3.8220, 3.8395), (350, 100): (25.935, 0.3938, 35.5288, 183.4266, 3.7654, 3.7829), (350, 120): (29.12, 0.4935, 40.0814, 206.2116, 4.2458, 4.2682),
       (400, 60): (29.64, 0.3938, 41.1304, 208.495, 4.3960, 4.4135), (400, 80): (29.64, 0.3938, 40.9984, 208.495, 4.3520, 4.3695), (400, 100): (29.64, 0.3938, 40.8288, 208.495, 4.2954, 4.3129), (400, 120): (33.28, 0.4935, 46.0814, 234.1612, 4.8458, 4.8682)}
for tipo in "AB":
    f = familia("CCS " + tipo, "Caixa coletora de sarjeta com grelha de " + ("concreto" if tipo == "A" else "aço"), "Caixas coletoras", "1.22" if tipo == "A" else "1.23 (a), (b) e (c)", "ponto",
                "Origem na borda do acostamento da sarjeta, no nível da grelha; a direção é a da sarjeta e o bueiro sai para o lado da pista (Espelhar inverte). O recorte da sarjeta na parede e a escada marinheiro não são desenhados.")
    for (P, D), (esc, magro, fo, aco, ca, cb) in CCS.items():
        A = 160 if D == 120 else 125
        h = 10 if P == 200 else 20
        conc, borda = (ca, 5) if tipo == "A" else (cb, 12)
        X, y0, y1 = A / 2, -120, 20
        zf = -P + 20
        con = [plano(ret(-X - 20, X + 20, y0, y1), -P, zf), plano(ret(-X - 20, -X, y0, y1), zf, 0), plano(ret(X, X + 20, y0, y1), zf, 0),
               plano(ret(-X, X, y0, y0 + 20), zf, -10), plano(ret(-X, X, y0, y0 + borda), -10, 0), plano(ret(-X, X, y1 - borda, y1), -10, 0)]
        zc = zf + h + D / 2
        furo = [(D / 2 * math.cos(math.pi * k / 16), zc + D / 2 * math.sin(math.pi * k / 16)) for k in range(32)]
        parede = {"material": "concrete", "perfil": rr([(-X, zf), (X, zf), (X, -10), (-X, -10)]), "furos": [rr(furo)], "y": [0, 20]}
        lastro = [plano(ret(-X - 25, X + 25, y0 - 5, y1 + 5), -P - 5, -P), plano(ret(-X, X, -100, 0), zf, lambda x, y: zf + h - 0.02 * y)]
        gre, ym = [], (y0 + y1) / 2
        if tipo == "A":  # nervuras de 127 x 30: alma de 15 e pontas de 13,5
            n = 4 if A == 125 else 5
            for i in range(n):
                x = (i - (n - 1) / 2) * A / n
                t = [(-15, -63.5), (15, -63.5), (15, -50), (7.5, -50), (7.5, 50), (15, 50), (15, 63.5), (-15, 63.5), (-15, 50), (-7.5, 50), (-7.5, -50), (-15, -50)]
                gre.append(plano([(x + a, ym + b) for a, b in t], -10, 0))
            q = [("Grelha: fôrma (m²)", 2.3 if A == 125 else 2.875), ("Grelha: aço CA-50 (kg)", 12.3668 if A == 125 else 15.4585), ("Grelha: concreto fck ≥ 25 MPa (m³)", 0.0924 if A == 125 else 0.1155)]
        else:            # quadro de cantoneira 2.1/2" x 3/8" e vergalhões de 12,5 mm
            y, w, t = 56.5, 6.35, 0.95
            for sg in (1, -1):
                gre.append(plano(ret(-X, X, *sorted((ym + sg * y, ym + sg * (y - w)))), -t, 0, "steel"))
                gre.append(plano(ret(-X, X, *sorted((ym + sg * y, ym + sg * (y - t)))), -w, -t, "steel"))
                gre.append(plano(ret(*sorted((sg * X, sg * (X - w))), ym - y + w, ym + y - w), -t, 0, "steel"))
            n = 10 if A == 125 else 14
            for i in range(n):
                x = (i - (n - 1) / 2) * (A - 2 * w) / n
                gre.append(plano(ret(x - 0.625, x + 0.625, ym - y + w, ym + y - w), -t - 1.25, -t, "steel"))
            q = [("Grelha: aço CA-50 (kg)", 11.2858 if A == 125 else 15.4095), ("Grelha: tubo de aço DN 3/4\" (m)", 0.07), ("Grelha: cantoneira de aço 2 1/2 x 2 1/2 x 3/8 (kg)", 39.5627 if A == 125 else 45.7087), ("Grelha: solda (cm³)", 69.1524 if A == 125 else 88.7107)]
        vol = sum(map(volume, con)) + (area(parede["perfil"]) - math.pi * D * D / 4) * 20 / 1e6
        disp(f, "CCS %d-%d %s" % (P, D, tipo), [("Profundidade", P), ("A", A), ("Diâmetro do bueiro de saída", D), ("h", h), ("Espessura", 20)], [(ESC, esc), ("Concreto magro (m³)", magro), (FORMA, fo), (ACO, aco), (C20, conc)] + q,
             con + [parede] + lastro + gre, (0, zf + h), vol, conc)

# ------------------------------------------------------------------ Caixas coletoras de talvegue (Emenda 3, desenhos 6.9 a-f)
# Eixo y da peça = sentido do bueiro de saída. z = 0 na soleira das aberturas (terreno); o topo fica 60 cm acima.
CCT = {(250, 100): (0.3938, 23.1327, 159.6985, 2.5479), (250, 120): (0.4935, 25.7312, 179.1550, 2.8778),
       (300, 100): (0.3938, 28.4327, 184.7669, 3.0779), (300, 120): (0.4935, 31.7312, 207.1046, 3.4778),
       (350, 100): (0.3938, 33.7327, 205.8957, 3.6079), (350, 120): (0.4935, 37.7312, 230.7618, 4.0778),
       (400, 100): (0.3938, 39.0327, 230.9641, 4.1379), (400, 120): (0.4935, 43.7312, 258.7114, 4.6778)}
for tipo in "AB":
    f = familia("CCT " + tipo, "Caixa coletora de talvegue com grelha de " + ("concreto" if tipo == "A" else "aço"), "Caixas coletoras", "6.9 (a) a (c)" if tipo == "A" else "6.9 (d) a (f)", "ponto",
                "Emenda 3 (28/11/2024). Origem no centro da caixa, na soleira das aberturas (terreno); o topo fica 60 cm acima e o bueiro sai no sentido do fluxo. "
                + ("A nervura do álbum tem 127 cm e o encaixe 124 cm: foi desenhada com 124. " if tipo == "A" else "A articulação da grelha não é desenhada. ") + "A escada marinheiro não é desenhada.")
    f["saida"] = "sentido"
    for (P, D), (magro, fo, aco, conc) in CCT.items():
        A = 160 if D == 120 else 125
        X, enc = A / 2, 10 if tipo == "A" else 15  # encaixe da grelha
        zb, topo = 60 - P, 60
        zf = zb + 20
        lados = [(-X - 20, -X), (X, X + 20)]
        con = [plano(ret(-X - 20, X + 20, -70, 70), zb, zf), plano(ret(-X, X, -70, -50), zf, 0)]
        for a, b in lados:
            con += [plano(ret(a, b, -70, 70), zf, 0), plano(ret(a, b, -70, -50), 0, 30), plano(ret(a, b, 50, 70), 0, 30), plano(ret(a, b, -70, 70), 30, topo)]
        con += [plano(ret(-X, X, -70, -50), 30, topo - enc), plano(ret(-X, X, -70, -62), topo - enc, topo), plano(ret(-X, X, 62, 70), topo - enc, topo)]
        zc = zf + 20 + D / 2
        furo = [(D / 2 * math.cos(math.pi * k / 16), zc + D / 2 * math.sin(math.pi * k / 16)) for k in range(32)]
        parede = {"material": "concrete", "perfil": rr([(-X, zf), (X, zf), (X, topo - enc), (-X, topo - enc)]), "furos": [rr(furo)], "y": [50, 70]}
        lastro = [plano(ret(-X - 25, X + 25, -75, 75), zb - 5, zb), plano(ret(-X, X, -50, 50), zf, lambda x, y: zf + 20 + 0.02 * (50 - y))]
        gre = []
        if tipo == "A":
            n = 4 if A == 125 else 5
            for i in range(n):
                x = (i - (n - 1) / 2) * A / n
                t = [(-15, -62), (15, -62), (15, -50), (7.5, -50), (7.5, 50), (15, 50), (15, 62), (-15, 62), (-15, 50), (-7.5, 50), (-7.5, -50), (-15, -50)]
                gre.append(plano([(x + a, b) for a, b in t], topo - enc, topo))
            q = [("Grelha: fôrma (m²)", 2.3 if A == 125 else 2.8375), ("Grelha: aço CA-50 (kg)", 15.7152 if A == 125 else 19.6442), ("Grelha: concreto fck ≥ 20 MPa (m³)", 0.0924 if A == 125 else 0.1155)]
        else:  # quadro de cantoneira 2.1/2" x 3/8" e 10 vergalhões de 12,5 mm (11,2710 kg nas duas larguras)
            y, w, t, zg = 62, 6.35, 0.95, topo - enc + 6.35
            for sg in (1, -1):
                gre.append(plano(ret(-X, X, *sorted((sg * y, sg * (y - w)))), zg - t, zg, "steel"))
                gre.append(plano(ret(-X, X, *sorted((sg * y, sg * (y - t)))), zg - w, zg - t, "steel"))
                gre.append(plano(ret(*sorted((sg * X, sg * (X - w))), w - y, y - w), zg - t, zg, "steel"))
            for i in range(10):
                x = (i - 4.5) * (A - 2 * w) / 10
                gre.append(plano(ret(x - 0.625, x + 0.625, w - y, y - w), zg - t - 1.25, zg - t, "steel"))
            q = [("Grelha: aço CA-50 12,5 mm (kg)", 11.2710), ("Grelha: aço CA-50 16 mm (kg)", 1.294 if A == 125 else 1.515), ("Grelha: tubo de aço DN 1\" (m)", 0.256 if A == 125 else 0.3072),
                 ("Grelha: cantoneira de aço 2 1/2 x 2 1/2 x 3/8 (kg)", 42.411 if A == 125 else 48.544), ("Grelha: chapa de aço 3/8\" (kg)", 0.374), ("Grelha: solda (cm³)", 95.9153 if A == 125 else 99.2753)]
        vol = sum(map(volume, con)) + (area(parede["perfil"]) - math.pi * D * D / 4) * 20 / 1e6
        disp(f, "CCT %d-%d %s" % (P, D, tipo), [("Profundidade", P), ("Comprimento", 140), ("Largura", A + 40), ("A", A), ("Diâmetro do bueiro de saída", D), ("Abertura: altura", 30), ("Espessura", 20)],
             [("Concreto magro (m³)", magro), (FORMA, fo), (ACO, aco), (C20, conc)] + q, con + [parede] + lastro + gre, (0, zf + 20), vol, conc)

doc = {"fonte": {"publicacao": "DNIT IPR-736, Emenda 2 (cap. 1), republicada em 04/03/2024, e Emenda 3 (cap. 6), de 28/11/2024",
                 "observacao": "Gerado por tools/gerar_drenagem_superficial.py. Substitui os desenhos do capítulo 1 da edição de 2018."}, "familias": familias}
with open(SAIDA, "w", encoding="utf-8", newline="\n") as fh:
    json.dump(doc, fh, ensure_ascii=False, separators=(",", ":"))
    fh.write("\n")
print("%d famílias, %d dispositivos, %d KB" % (len(familias), sum(len(x["dispositivos"]) for x in familias), os.path.getsize(SAIDA) // 1024))
for cod, calc, album in conferencia:
    dif = (calc / album - 1) * 100
    if abs(dif) > 1:
        print("%-16s calculado %.4f  álbum %.4f  %+.1f %%" % (cod, calc, album, dif))
