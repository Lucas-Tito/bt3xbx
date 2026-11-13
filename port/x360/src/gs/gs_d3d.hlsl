// F3, etapa 7: os shaders do backend D3D9 do 360 (gs_d3d.cpp), compilados pelo fxc do XDK no build
// (port/x360/tools/build_f2.sh), nunca no boot. Tradução de port/src/gs/shaders/gs.vert e gs.frag, sem a saída do
// byte de alfa à parte (outAux): no 360 o alvo é um só (ver o cabeçalho do gs_d3d.cpp).

// ---- primitivas do GS (Vtx de gs_draw.h: posição em pixels do GS, cor em 4 bytes, s, t, q)

struct GsEntrada { float3 pos : POSITION; float4 cor : COLOR0; float3 stq : TEXCOORD0; };
struct GsSaida { float4 pos : POSITION; float4 cor : COLOR0; float3 stq : TEXCOORD0; };

// (F5, etapa 8, 720p, etapa 2) xy: 2 / largura e 2 / altura do alvo em pixels do GS (recorte_poe no gs_d3d.cpp; 1 / 512
// com o alvo de 1024, o de antes). Dos vs_gs e vs_vu* (vu_pos). (etapa 3) A área em pixels do GS em qualquer escala: a
// viewport, do tamanho do alvo em pixels de saída, faz a escala.
float4 recorte : register(c14);

GsSaida vs_gs(GsEntrada e) {
    GsSaida s;
    // a área do alvo em pixels do GS (0..1024 sem BT3_ALVO_AREA) cobre o recorte; +Y do recorte é o alto da imagem, como
    // na SDL GPU
    // A profundidade presa em 0..1: o GS aceita z além do formato do buffer (os glifos do texto do cartão vêm com
    // 0x0FFFFFF0 num Z24, z / zmax perto de 16), o PC liga GL_DEPTH_CLAMP (e a SDL GPU desliga o corte), e o D3D9 do
    // 360 cortaria a primitiva inteira.
    s.pos = float4(e.pos.x * recorte.x - 1.0f, 1.0f - e.pos.y * recorte.y, saturate(e.pos.z), 1.0f);
    // UBYTE4N no Xenos: os bytes r, g, b, a da memória chegam como (a, b, g, r) (medido na etapa 6)
    s.cor = e.cor.wzyx;
    s.stq = e.stq;
    return s;
}

// F8/14: destino nativo só no miolo marcado. Mantém a viewport e a EDRAM;
// o canto da textura guarda um texel físico por pixel do GS.
float4 desfoqueDestino : register(c13); // xy: área lógica / tamanho físico
GsSaida vs_gs_baixo(GsEntrada e) {
    GsSaida s = vs_gs(e);
    s.pos.xy = float2(e.pos.x * recorte.x * desfoqueDestino.x - 1.0f,
                     1.0f - e.pos.y * recorte.y * desfoqueDestino.y);
    return s;
}

// (720p, BT3_AFIADO, bit 1) O vs_gs da arte 2D afiada: o mesmo, mais a caixa da peça (TEXCOORD1: o menor e o maior uv dos
// vértices da primitiva, que o gs_d3d.cpp põe em cada um; ver chamadas_af). Igual nos três vértices, a interpolação a
// entrega igual em todos os pixels.
struct GsEntradaAf { float3 pos : POSITION; float4 cor : COLOR0; float3 stq : TEXCOORD0; float4 caixa : TEXCOORD1; };
struct GsSaidaAf { float4 pos : POSITION; float4 cor : COLOR0; float3 stq : TEXCOORD0; float4 caixa : TEXCOORD1; };
GsSaidaAf vs_gs_af(GsEntradaAf e) {
    GsEntrada g;
    GsSaida o;
    GsSaidaAf s;
    g.pos = e.pos;
    g.cor = e.cor;
    g.stq = e.stq;
    o = vs_gs(g);
    s.pos = o.pos;
    s.cor = o.cor;
    s.stq = o.stq;
    s.caixa = e.caixa;
    return s;
}

float4 modo : register(c0); // x: textura (0 nenhuma, 1 da memória do GS, 2 um alvo, 3 pacote), y: TFX, z: TCC, w: teste de alfa (0 desligado, senão ATST + 1)
float4 misc : register(c1); // x: AREF (0..255); y: DATE (0, 1 passa com o bit 7 zerado, 2 com ele ligado); z: FBA; w: pixels de saída por pixel do GS na arte 2D (0: não; a escala, 720p, etapa 3)
float4 rect : register(c2); // modo.x == 2: a faixa de uv que pode ser lida
float4 alvo : register(c3); // xy: 1 / tamanho do alvo em pixels (a cópia para o DATE); zw: tamanho da textura em texels
// (o de um alvo como textura: o alvo lógico, 1024 x 1024)
float4 esc : register(c6);  // (720p, etapa 2) xy: o uv de um alvo como textura levado à textura de verdade (1024 / a área
                            // do GS que ela cobre; 1 nas outras texturas e com a área de 1024 x 1024)

sampler2D tex : register(s0);
sampler2D dateTex : register(s1); // cópia da cor do alvo, para o teste de alfa do destino

struct GsPixel { float4 cor : COLOR0; float3 stq : TEXCOORD0; float2 vpos : VPOS; };

// (F5, etapa 8, 720p, BT3_AFIADO; docs/x360/plano/F5/08-720p.md, seção 10) A arte 2D lida por pixel de saída com o
// bilinear afiado, nas escalas maiores que 1 (o ps_gs_af, que o prepara do gs_d3d.cpp escolhe só para a arte 2D com
// textura da memória do GS). O sampler fica no ponto e as quatro leituras caem nos centros dos texels: a mistura é a conta
// daqui, igual com o filtro do jogo linear ou no ponto. Por eixo, com p texels por pixel de saída:
//   - p perto de 1: o texel do centro do pixel (cada coluna uma vez, nítida; o HUD estreitado do 16:9 na 1,33);
//   - p < 1 (ampliada) e a arte nítida (o jogo pediu o ponto, ou um texel por pixel do GS): o texel inteiro no miolo e a
//     mistura com o vizinho só a menos de meio pixel de saída da borda, com o peso da parte do pixel que cai nele (a
//     média do pixel de saída sobre os texels): no máximo um pixel misturado por borda;
//   - senão, o filtro do jogo no centro do pixel (o ponto: o texel do centro; o linear: o bilinear de sempre).
// A peça (a caixa: o menor e o maior uv dos vértices da primitiva, em texels, lo e hi por eixo). O GS lê a arte 2D no
// canto de cada pixel dele e fica com o texel inteiro: a fração da coordenada no canto da peça some (o HUD manda o uv no
// centro do texel, u * 16 + 8: 0,5). A arte da peça ocupa então os texels de lo - fr a hi - fr, a grade que o GS mostra;
// a leitura por pixel de saída fica nessa grade (sem isso, meio texel deslocada: a última linha da peça puxava a linha
// de baixo da folha, e o HUD estreitado na 1,33, com p = 1 e a borda da peça em pixel inteiro, lia na fronteira entre
// dois texels) e as duas leituras, presas aos centros dos texels da peça: nada de fora dela entra na mistura. O linear
// do jogo (lin) fica como antes: no centro do pixel ele não passa do que o GS lê no canto. Com um texel por pixel e a
// borda da peça bem no centro de um pixel, a leitura cai na fronteira entre dois texels: 1/64 de texel no sentido do
// eixo da tela (sentido: a derivada do t nele) decide pelo texel da metade de baixo ou da direita do pixel, o mesmo com a
// peça espelhada (sem isso, um texel em dois pixels e o da ponta perdido).
float4 afiadoJogo : register(c8); // x: 1 se o jogo pediu o filtro linear (o sampler fica no ponto)
void afiado_eixo(float t, float p, float pGs, float lo, float hi, float sentido, out float a, out float b, out float w) {
    bool um = abs(p - 1.0f) < 0.02f;
    bool nitido = afiadoJogo.x == 0.0f || abs(pGs - 1.0f) < 0.02f;
    bool afia = !um && nitido && p < 1.0f;
    bool lin = !um && !nitido;
    float fr = lo - floor(lo + 1.0f / 64.0f);      // a fração que o canto do GS joga fora (0 ou 0,5 na prática)
    float e0 = lo - fr + 0.5f;                     // o centro do primeiro texel da peça
    float e1 = max(hi - fr - 0.5f, e0);            // o do último (ao menos um texel: uma linha ou um ponto)
    float te = lin ? t : t - fr + (um ? sign(sentido) / 64.0f : 0.0f);
    float i = floor(te);
    float c = te - i - 0.5f;                       // do centro do texel: -0,5 a 0,5
    float r = 0.5f - 0.5f * p;                     // a meia largura do miolo, em texels
    float g = (c - clamp(c, -r, r)) / max(p, 1.0f / 4096.0f); // o peso do vizinho, com o lado: -0,5 a 0,5
    float il = floor(t - 0.5f);
    a = lin ? il + 0.5f : clamp(i + 0.5f, e0, e1);
    b = lin ? il + 1.5f : afia ? clamp(i + 0.5f + sign(g), e0, e1) : a;
    w = lin ? t - 0.5f - il : afia ? abs(g) : 0.0f;
}
float4 afiado_le(float2 uv0, float2 dx, float2 dy, float4 caixa) {
    float2 tam = alvo.zw;
    float2 p = float2(abs(dx.x) + abs(dy.x), abs(dx.y) + abs(dy.y)) * tam; // texels por pixel de saída
    float2 t = uv0 * tam;
    float s = abs(misc.w); // pixels de saída por pixel do GS
    float2 a, b, w;
    float4 cx = caixa * tam.xyxy; // a caixa da peça em texels
    afiado_eixo(t.x, p.x, p.x * s, cx.x, cx.z, dx.x, a.x, b.x, w.x);
    afiado_eixo(t.y, p.y, p.y * s, cx.y, cx.w, dy.y, a.y, b.y, w.y);
    a /= tam;
    b /= tam;
    float4 t00 = tex2Dlod(tex, float4(a.x, a.y, 0.0f, 0.0f)), t10 = tex2Dlod(tex, float4(b.x, a.y, 0.0f, 0.0f));
    float4 t01 = tex2Dlod(tex, float4(a.x, b.y, 0.0f, 0.0f)), t11 = tex2Dlod(tex, float4(b.x, b.y, 0.0f, 0.0f));
    return lerp(lerp(t00, t10, w.x), lerp(t01, t11, w.x), w.y);
}

// (Pendência 27, 13/11/2026) A arte 2D reduzida da vista do Tag Team com a tela dividida: o HUD de cada vista é o do jogo
// levado a 0,5 pelo gs_draw.c (tagHudViewport), dois texels por pixel do GS, e o gs_draw.c (sob PORT_X360) marca esses
// desenhos com a escala da vista no orig.z (reduzida_usa no gs_d3d.cpp). O jogo pede o filtro linear no HUD; o bilinear no
// pixel da borda da peça lia a linha ou a coluna da folha de fora dela (a peça vizinha), com ou sem o afiado: a linha
// embaixo da barra de vida e do retrato. Aqui o filtro do jogo (o c8, como no ps_gs_af: o sampler fica no ponto) com as
// leituras presas aos centros dos texels da peça, a caixa do afiado_eixo (lo - fr a hi - fr). afiado: t no centro do pixel
// de saída levado à grade do GS pela fração, como no afiado_eixo; sem ele, t no canto do pixel do GS, como o gs_pixel na
// arte 2D. As quatro leituras no nível 0 (tex2Dlod), como no afiado_le; a mistura é a conta daqui, em float (o bilinear do
// hardware tinha os pesos dele: no miolo a cor pode mudar no último bit). O modelo é o reduzida_eixo do
// port/x360/tools/teste_afiado.c.
void reduzida_eixo(float t, float lo, float hi, uniform bool afiado, out float a, out float b, out float w) {
    bool lin = afiadoJogo.x != 0.0f;
    float fr = lo - floor(lo + 1.0f / 64.0f);
    float e0 = lo - fr + 0.5f;
    float e1 = max(hi - fr - 0.5f, e0);
    float te = afiado ? t - fr : t;
    float il = floor(te - 0.5f);
    a = clamp((lin ? il : floor(te)) + 0.5f, e0, e1);
    b = lin ? clamp(il + 1.5f, e0, e1) : a;
    w = lin ? te - 0.5f - il : 0.0f;
}
float4 reduzida_le(float2 uv0, float2 dx, float2 dy, float2 f, float4 caixa, uniform bool afiado) {
    float2 tam = alvo.zw;
    float2 uv = uv0;
    if (!afiado) {
        float s = abs(misc.w);
        float2 g = floor(f / s) * s;
        uv = uv0 - (dx * (f.x - g.x) + dy * (f.y - g.y));
    }
    float2 t = uv * tam;
    float4 cx = caixa * tam.xyxy;
    float2 a, b, w;
    reduzida_eixo(t.x, cx.x, cx.z, afiado, a.x, b.x, w.x);
    reduzida_eixo(t.y, cx.y, cx.w, afiado, a.y, b.y, w.y);
    a /= tam;
    b /= tam;
    float4 t00 = tex2Dlod(tex, float4(a.x, a.y, 0.0f, 0.0f)), t10 = tex2Dlod(tex, float4(b.x, a.y, 0.0f, 0.0f));
    float4 t01 = tex2Dlod(tex, float4(a.x, b.y, 0.0f, 0.0f)), t11 = tex2Dlod(tex, float4(b.x, b.y, 0.0f, 0.0f));
    return lerp(lerp(t00, t10, w.x), lerp(t01, t11, w.x), w.y);
}

// F8/14: tradução do GS_BLOCK do PC, em uv lógico do GS. Cada vizinho
// é preso ao centro extremo do CLAMP antes das leituras internas do bloco.
// Só ps_gs_bloco inclui estas leituras. DATE continua no gs_pixel comum.
float4 desfoqueBloco : register(c10); // x: texels físicos por pixel do GS
float4 desfoque_bloco(float2 c) {
    c = clamp(c, rect.xy, rect.zw);
    if (desfoqueBloco.x < 2.5f) return tex2Dlod(tex, float4(c * esc.xy, 0.0f, 0.0f));
    float2 q = 0.25f / float2(1024.0f, 1024.0f);
    return 0.25f * (tex2Dlod(tex, float4((c + float2(-q.x, -q.y)) * esc.xy, 0.0f, 0.0f)) +
                    tex2Dlod(tex, float4((c + float2(q.x, -q.y)) * esc.xy, 0.0f, 0.0f)) +
                    tex2Dlod(tex, float4((c + float2(-q.x, q.y)) * esc.xy, 0.0f, 0.0f)) +
                    tex2Dlod(tex, float4((c + q) * esc.xy, 0.0f, 0.0f)));
}
float4 desfoque_bilinear(float2 uv) {
    float2 g = float2(1024.0f, 1024.0f);
    float2 at = uv * g - 0.5f, i = floor(at), f = at - i;
    float2 c = (i + 0.5f) / g, d = 1.0f / g;
    return lerp(lerp(desfoque_bloco(c), desfoque_bloco(c + float2(d.x, 0.0f)), f.x),
                lerp(desfoque_bloco(c + float2(0.0f, d.y)), desfoque_bloco(c + d), f.x), f.y);
}

// O corpo do pixel shader das primitivas do GS e dos programas da VU1 (ps_gs e ps_gsz abaixo). (BT3_AFIADO) afiado, só no
// ps_gs_af: a leitura da arte 2D pelo afiado_le, com a caixa da peça; falso nos outros, que saem como antes (a caixa
// não é lida). (F8, BT3_OTIM_SEMTEX; docs/x360/plano/F8/09-escala.md) semTex, só no ps_gs_semt e no ps_gsz_semt, que o
// gs_d3d.cpp escolhe só para desenhos sem textura (modo.x 0): sem a leitura da textura, que com modo.x 0 ninguém usa (o uv
// e os gradientes, que só ela lia, o fxc tira). O ramo da função da textura fica, com t zero e nunca tomado (modo.x 0):
// sem ele, o fxc junta o cor.a * k com o * 128 do teste de alfa num mad só (cor.a * 255 + 0,5), outra ordem de contas;
// com ele, a listagem tem o mul e o mad do geral. O DATE, o teste de alfa e o FBA são o mesmo texto. Falso nos outros,
// cujo microcódigo sai igual ao de antes.
float4 mipAlfa : register(c12); // (BT3_MIPMAP_ALFA) x: a fração dos gradientes da cor no alfa da folhagem
// (pendência 27) reduz: a arte 2D reduzida da vista (reduzida_le, com a caixa; afiado escolhe o centro do pixel de saída),
// só no ps_gs_red e no ps_gs_red_af; o gs_pixel de sempre é este com reduz falso.
float4 gs_pixel_r(float4 cor, float3 stq, float2 vpos, float4 caixa, uniform bool afiado, uniform bool semTex, uniform bool blocos,
                  uniform bool reduz) {
    float k = 255.0f / 128.0f;
    // o centro do pixel em qualquer convenção do VPOS (inteiro ou com o meio pixel): o gl_FragCoord do GL
    float2 f = floor(vpos) + 0.5f;
    if (misc.y != 0.0f) {
        // TEST.DATE: o bit 7 do alfa já gravado. Sem o byte à parte, vale o alfa da cor: ela guarda min(A / 0x80, 1),
        // e o bit 7 está ligado exatamente quando ela chega a 1.
        // (o microcódigo do Xenos não tem `discard`: o fxc do XDK só aceita clip)
        bool ligado = tex2D(dateTex, f * alvo.xy).a >= 254.5f / 255.0f;
        clip(ligado != (misc.y > 1.5f) ? -1.0f : 1.0f);
    }
    float3 rgb = cor.rgb;
    float a = cor.a * k;
    // o gradiente fora de qualquer desvio (o fxc recusa tex2D com gradiente dentro de desvio dinâmico)
    float2 uv0 = stq.xy / stq.z;
    float2 dx = ddx(uv0), dy = ddy(uv0);
    float2 uv = uv0;
    float4 t;
    if (reduz) {
        t = reduzida_le(uv0, dx, dy, f, caixa, afiado);
    } else if (afiado) {
        t = afiado_le(uv0, dx, dy, caixa);
    } else {
        if (misc.w != 0.0f) {
            // arte 2D: a coordenada onde o GS a toma, no canto do pixel do GS a que este pixel pertence (gs.frag).
            // (o caminho do pacote de texturas, misc.w < 0, não existe no 360: sem pacote, ver TexPack_Count)
            float s = abs(misc.w);
            float2 g = floor(f / s) * s;
            uv = uv0 - (dx * (f.x - g.x) + dy * (f.y - g.y));
            // Desenhada texel por pixel do GS, a arte 2D é lida no ponto, como o rasterizador de referência faz (o texel
            // u >> 4 do pixel inteiro): a coordenada do GS cai na borda do texel, e o filtro linear ali faz a média de
            // quatro (o título saía macio). Ampliada ou reduzida, segue com o filtro que o jogo pediu.
            float2 passo = float2(abs(dx.x) + abs(dy.x), abs(dx.y) + abs(dy.y)) * s * alvo.zw; // texels por pixel do GS
            if (abs(passo.x - 1.0f) < 0.02f && abs(passo.y - 1.0f) < 0.02f) {
                uv = (floor(uv * alvo.zw + 1.0f / 64.0f) + 0.5f) / alvo.zw;
            }
        }
        float2 gx = dx, gy = dy;
        if (modo.x == 2.0f) {
            uv = clamp(uv, rect.xy, rect.zw);
            // (BT3_MIPMAP) na região presa, só o nível 0: um nível reduzido misturaria a borda com o vizinho na textura
            gx = float2(0.0f, 0.0f);
            gy = float2(0.0f, 0.0f);
        }
        // (semTex: sem a leitura)
        t = blocos ? desfoque_bilinear(uv) : semTex ? float4(0.0f, 0.0f, 0.0f, 0.0f) : tex2Dgrad(tex, uv * esc.xy, gx * esc.xy, gy * esc.xy);
        if (modo.w != 0.0f && !blocos && !semTex) {
            // (BT3_MIPMAP) com teste de alfa (a folhagem recortada), o alfa do nível 0: o recorte é o do PS2 a qualquer
            // distância; a média dos níveis menores misturava folha e buraco e a planta sumia. A cor segue filtrada.
            // (BT3_MIPMAP_ALFA, c12.x) os gradientes a uma fração dos da cor: 0 o nível 0, 0,5 um nível mais nítido que a cor
            t.a = tex2Dgrad(tex, uv * esc.xy, gx * esc.xy * mipAlfa.x, gy * esc.xy * mipAlfa.x).a;
        }
    }
    if (modo.x != 0.0f) {
        if (modo.x != 2.0f) {
            t.a *= k; // textura da memória do GS: o alfa do GS (0x80 opaco, até 0xFF)
        }
        if (modo.y == 0.0f) {
            rgb = t.rgb * cor.rgb * k;
            if (modo.z != 0.0f) a = t.a * a;
        } else if (modo.y == 1.0f) {
            rgb = t.rgb;
            if (modo.z != 0.0f) a = t.a;
        } else {
            rgb = t.rgb * cor.rgb * k + cor.aaa;
            if (modo.z != 0.0f) a = (modo.y == 2.0f) ? t.a + a : t.a;
        }
    }
    if (modo.w != 0.0f) {
        // o GS compara inteiros: arredonda (um valor igual ao AREF falharia por erro de float)
        float ag = floor(a * 128.0f + 0.5f);
        float fn = modo.w - 1.0f, ref = misc.x;
        bool passa = fn == 0.0f ? false : fn == 1.0f ? true : fn == 2.0f ? ag < ref : fn == 3.0f ? ag <= ref :
                     fn == 4.0f ? abs(ag - ref) < 0.5f : fn == 5.0f ? ag >= ref : fn == 6.0f ? ag > ref : abs(ag - ref) >= 0.5f;
        clip(passa ? 1.0f : -1.0f);
    }
    // FBA: o GS liga o bit 7 do alfa gravado, ou seja, alfa >= 0x80, que na cor é 1
    if (misc.z != 0.0f) {
        a = 1.0f;
    }
    return float4(saturate(rgb), saturate(a));
}

float4 gs_pixel(float4 cor, float3 stq, float2 vpos, float4 caixa, uniform bool afiado, uniform bool semTex, uniform bool blocos) {
    return gs_pixel_r(cor, stq, vpos, caixa, afiado, semTex, blocos, false);
}

float4 ps_gs(GsPixel e) : COLOR0 {
    return gs_pixel(e.cor, e.stq, e.vpos, float4(0.0f, 0.0f, 0.0f, 0.0f), false, false, false);
}
struct GsPixelAf { float4 cor : COLOR0; float3 stq : TEXCOORD0; float4 caixa : TEXCOORD1; float2 vpos : VPOS; };
float4 ps_gs_bloco(GsPixel e) : COLOR0 {
    return gs_pixel(e.cor, e.stq, e.vpos, float4(0.0f, 0.0f, 0.0f, 0.0f), false, false, true);
}

float4 ps_gs_af(GsPixelAf e) : COLOR0 {
    return gs_pixel(e.cor, e.stq, e.vpos, e.caixa, true, false, false);
}

// (pendência 27) a arte 2D reduzida da vista: sem o afiado (o canto do pixel do GS) e com ele (o centro do pixel de saída)
float4 ps_gs_red(GsPixelAf e) : COLOR0 {
    return gs_pixel_r(e.cor, e.stq, e.vpos, e.caixa, false, false, false, true);
}
float4 ps_gs_red_af(GsPixelAf e) : COLOR0 {
    return gs_pixel_r(e.cor, e.stq, e.vpos, e.caixa, true, false, false, true);
}

// F5, etapa 7 (segunda parte): o pixel shader dos programas da VU1 com o recorte pelo w (ver vu_pos abaixo). A
// profundidade sai por pixel, z / w com o z e o w interpolados em perspectiva, presa em 0..1: o depth clamp do PC
// (GL_DEPTH_CLAMP, ou o corte desligado na SDL GPU), que prende por fragmento.
struct GsPixelZ { float4 cor : COLOR0; float3 stq : TEXCOORD0; float2 zw : TEXCOORD1; float2 vpos : VPOS; };
struct GsSaidaZ { float4 cor : COLOR0; float z : DEPTH; };
GsSaidaZ ps_gsz(GsPixelZ e) {
    GsSaidaZ s;
    s.cor = gs_pixel(e.cor, e.stq, e.vpos, float4(0.0f, 0.0f, 0.0f, 0.0f), false, false, false);
    s.z = saturate(e.zw.x / e.zw.y);
    return s;
}

// (F8, BT3_OTIM_SEMTEX) O ps_gs e o ps_gsz dos desenhos sem textura (modo.x 0) que o especializado não pega: com DATE ou
// teste de alfa (e, sem o BT3_OTIM_PS, todos os sem textura). O gs_pixel sem a leitura da textura: no geral, com modo.x 0,
// a leitura da branca (com os gradientes do tex2Dgrad) era feita e jogada fora. As entradas são as do ps_gs e do ps_gsz (o
// stq chega e não é lido), para os vertex shaders de sempre.
float4 ps_gs_semt(GsPixel e) : COLOR0 {
    return gs_pixel(e.cor, e.stq, e.vpos, float4(0.0f, 0.0f, 0.0f, 0.0f), false, true, false);
}
GsSaidaZ ps_gsz_semt(GsPixelZ e) {
    GsSaidaZ s;
    s.cor = gs_pixel(e.cor, e.stq, e.vpos, float4(0.0f, 0.0f, 0.0f, 0.0f), false, true, false);
    s.z = saturate(e.zw.x / e.zw.y);
    return s;
}

// ---- F5, etapa 8, 720p, retomada (docs/x360/plano/F5/08-720p.md, seção 9): variantes do ps_gs e do ps_gsz que o
// prepara do gs_d3d.cpp escolhe por desenho (ps_escolhe), cada uma sob a sua chave e desligada por padrão. Os vertex
// shaders são os mesmos; sem o VPOS, que só o DATE e a arte 2D leem.
struct GsPixelR { float4 cor : COLOR0; float3 stq : TEXCOORD0; };
struct GsPixelRZ { float4 cor : COLOR0; float3 stq : TEXCOORD0; float2 zw : TEXCOORD1; };

// BT3_PS_TRIVIAL (diagnóstico: a imagem fica errada): a cor do vértice e nada mais, o teto do que um shader mais curto ganha.
float4 ps_gs_triv(GsPixelR e) : COLOR0 {
    return e.cor;
}
GsSaidaZ ps_gsz_triv(GsPixelRZ e) {
    GsSaidaZ s;
    s.cor = e.cor;
    s.z = saturate(e.zw.x / e.zw.y);
    return s;
}

// BT3_OTIM_PS: o gs_pixel de um desenho sem DATE (misc.y 0), sem arte 2D (misc.w 0), sem teste de alfa (modo.w 0) e sem
// alvo como textura (modo.x 0 ou 1: sem o rect, e o c6 é 1). Ali o gs_pixel lê em uv0 = stq.xy / stq.z, com os gradientes
// do próprio uv0 (tex2Dgrad: getGradients, serialize, setGradientH e V); aqui o tex2D, com os gradientes do hardware.
// As texturas do jogo têm um nível só, sem filtro de mip e com o mesmo filtro de perto e de longe (aplica_sampler), então
// o gradiente não muda o texel lido: a mesma conta, sem os desvios do que o desenho não usa. Sem textura (comTex falso,
// modo.x 0), nem a leitura. O resto é o texto do gs_pixel.
float4 gs_rapido(float4 cor, float3 stq, uniform bool comTex) {
    float k = 255.0f / 128.0f;
    float3 rgb = cor.rgb;
    float a = cor.a * k;
    if (comTex) {
        float4 t = tex2D(tex, stq.xy / stq.z);
        t.a *= k; // textura da memória do GS (modo.x 1): o alfa do GS (0x80 opaco, até 0xFF)
        if (modo.y == 0.0f) {
            rgb = t.rgb * cor.rgb * k;
            if (modo.z != 0.0f) a = t.a * a;
        } else if (modo.y == 1.0f) {
            rgb = t.rgb;
            if (modo.z != 0.0f) a = t.a;
        } else {
            rgb = t.rgb * cor.rgb * k + cor.aaa;
            if (modo.z != 0.0f) a = (modo.y == 2.0f) ? t.a + a : t.a;
        }
    }
    // FBA: o GS liga o bit 7 do alfa gravado, ou seja, alfa >= 0x80, que na cor é 1
    if (misc.z != 0.0f) {
        a = 1.0f;
    }
    return float4(saturate(rgb), saturate(a));
}
float4 ps_gs_tex(GsPixelR e) : COLOR0 {
    return gs_rapido(e.cor, e.stq, true);
}
float4 ps_gs_sem(GsPixelR e) : COLOR0 {
    return gs_rapido(e.cor, e.stq, false);
}
GsSaidaZ ps_gsz_tex(GsPixelRZ e) {
    GsSaidaZ s;
    s.cor = gs_rapido(e.cor, e.stq, true);
    s.z = saturate(e.zw.x / e.zw.y);
    return s;
}
GsSaidaZ ps_gsz_sem(GsPixelRZ e) {
    GsSaidaZ s;
    s.cor = gs_rapido(e.cor, e.stq, false);
    s.z = saturate(e.zw.x / e.zw.y);
    return s;
}

// ---- cópia de uma textura para a tela: a volta de um alvo para a EDRAM e o present

struct CopiaEntrada { float2 pos : POSITION; float2 uv : TEXCOORD0; };
struct CopiaSaida { float4 pos : POSITION; float2 uv : TEXCOORD0; };

CopiaSaida vs_copia(CopiaEntrada e) {
    CopiaSaida s;
    s.pos = float4(e.pos, 0.0f, 1.0f);
    s.uv = e.uv;
    return s;
}

float4 ps_copia(float2 uv : TEXCOORD0) : COLOR0 {
    return tex2D(tex, uv);
}

// (BT3_AFIADO, bit 2) A cópia para a tela com o bilinear afiado: a imagem do GS ampliada (na 1,33 com o 16:9, 1,875 x
// 1,205) com cada pixel inteiro no miolo e a mistura só a menos de meio pixel da tela da borda; reduzida (a escala 2),
// o bilinear de sempre. O sampler é o linear da cópia: uma leitura, no ponto que dá o peso certo aos dois texels.
float4 copiaTam : register(c9); // xy: o tamanho da textura em texels; zw: 1 / xy
float afiado_copia_eixo(float t, float p) {
    float i = floor(t);
    float c = t - i - 0.5f;
    float r = max(0.5f - 0.5f * p, 0.0f);
    return i + 0.5f + (c - clamp(c, -r, r)) / clamp(p, 1.0f / 4096.0f, 1.0f);
}
// (BT3_FILTRO_PS2) O filtro antitremulação do PS2: o jogo mostra os dois circuitos de leitura com a mesma imagem, o
// circuito 1 uma linha abaixo, misturados meio a meio (PMODE 0x7F23; Gfx_SetDisplayRegs, src/sys/gfx.c). Cada linha da
// tela é a média da linha do GS com a de cima. x: 1 ligado; y: uma linha do GS em uv (1 / altura da área).
float4 copiaFiltro : register(c11);
float4 ps_copia_af(float2 uv : TEXCOORD0) : COLOR0 {
    float2 t = uv * copiaTam.xy;
    float2 p = float2(abs(ddx(t.x)) + abs(ddy(t.x)), abs(ddx(t.y)) + abs(ddy(t.y)));
    float2 q = float2(afiado_copia_eixo(t.x, p.x), afiado_copia_eixo(t.y, p.y)) * copiaTam.zw;
    float4 c = tex2Dlod(tex, float4(q, 0.0f, 0.0f));
    if (copiaFiltro.x > 0.5f) {
        c = 0.5f * (c + tex2Dlod(tex, float4(q.x, q.y - copiaFiltro.y, 0.0f, 0.0f)));
    }
    return c;
}

// (720p, BT3_FXAA; docs/x360/plano/F5/08-720p.md, seção 12) O FXAA de console numa passada, na resolução interna: a parte
// usada da textura do quadro, pixel a pixel (o vs_copia leva o retângulo; uv no centro do texel), antes da cópia para a tela.
// Escrito a partir do algoritmo publicado do FXAA 3.11 (a variante de console). A luma é calculada: o alfa é o do GS. O
// sampler é o linear da cópia, preso na borda; tex2Dlod porque as leituras depois do teste estão num ramo. copiaTam (c9): zw
// é um texel em uv. Sai com o alfa do centro. O modelo das mesmas contas: port/x360/tools/teste_fxaa.c.
#define FXAA_LIMIAR 0.125f    // o contraste mínimo, relativo ao máximo dos cantos
#define FXAA_LIMIAR_MIN 0.05f // e o absoluto (o escuro)
#define FXAA_NITIDEZ 8.0f     // quanto as leituras longe se afastam ao longo da borda (até 2 x 2 texels)
float fxaa_luma(float3 c) {
    return dot(c, float3(0.299f, 0.587f, 0.114f));
}
float4 fxaa_le(float2 uv) {
    return tex2Dlod(tex, float4(uv, 0.0f, 0.0f));
}
float4 ps_fxaa(float2 uv : TEXCOORD0) : COLOR0 {
    float2 t = copiaTam.zw;
    float4 m = fxaa_le(uv);
    // os quatro cantos, meio texel na diagonal: cada um a média de 2 x 2
    float nw = fxaa_luma(fxaa_le(uv + float2(-0.5f, -0.5f) * t).rgb);
    float ne = fxaa_luma(fxaa_le(uv + float2(0.5f, -0.5f) * t).rgb);
    float sw = fxaa_luma(fxaa_le(uv + float2(-0.5f, 0.5f) * t).rgb);
    float se = fxaa_luma(fxaa_le(uv + float2(0.5f, 0.5f) * t).rgb);
    float lm = fxaa_luma(m.rgb);
    float maxC = max(max(nw, ne), max(sw, se));
    float minC = min(min(nw, ne), min(sw, se));
    float2 dir, dir1, dir2;
    float4 perto, longe;
    float d, lb;
    if (max(maxC, lm) - min(minC, lm) < max(FXAA_LIMIAR_MIN, maxC * FXAA_LIMIAR)) {
        return m; // sem borda: o caso da maior parte da tela
    }
    // a direção ao longo da borda (perpendicular ao gradiente dos cantos); zero num ponto isolado (as leituras caem no centro)
    d = sw - ne;
    lb = se - nw;
    dir = float2(d + lb, d - lb);
    dir1 = dir * rsqrt(max(dot(dir, dir), 1.0e-8f));
    perto = fxaa_le(uv - dir1 * (0.5f * t)) + fxaa_le(uv + dir1 * (0.5f * t));
    // as de longe: a direção esticada pelo menor componente, presa em 2, vezes 2 texels
    dir2 = clamp(dir1 / max(min(abs(dir1.x), abs(dir1.y)) * FXAA_NITIDEZ, 1.0f / 1024.0f), -2.0f, 2.0f);
    longe = (fxaa_le(uv - dir2 * (2.0f * t)) + fxaa_le(uv + dir2 * (2.0f * t))) * 0.25f + perto * 0.25f;
    // a média de quatro, ou a de duas se a de quatro sai do intervalo dos cantos (a leitura longe passou de outra borda)
    lb = fxaa_luma(longe.rgb);
    if (lb < minC || lb > maxC) {
        longe = perto * 0.5f;
    }
    return float4(longe.rgb, m.a);
}

// ---- F6, etapa 6: o filme direto (filme_desenha no gs_d3d.cpp, port/x360/src/f2/filme360.c). A vaga é uma textura L8
// de 512 x 672: Y nas linhas 0 a 447, Cb nas colunas 0 a 255 e Cr nas 256 a 511 das linhas 448 a 671. O vs_copia leva o
// retângulo do filme no alvo com uv de 0 a 1; o pixel do filme sai do uv, a cor é a do pixel (x / 2, y / 2), lidas no
// ponto, no centro do texel. A conta é a do Mpeg2_Next (plat_mpeg2.c: BT.601, 16 a 235 para 0 a 255, em 16.16 com
// deslocamento aritmético), com cada constante separada em 65536 vezes um inteiro mais o resto: as partes que sobram para
// o floor cabem inteiras num float (abaixo de 2^24) e a divisão por 65536 é exata, então o byte é o da CPU (refeito em
// float de 32 bits no teste_blocos.c, 0 pixels diferentes nos dois filmes).
float4 ps_filme(float2 uv : TEXCOORD0) : COLOR0 {
    float2 p = floor(uv * float2(512.0, 448.0));
    float2 c = floor(p * 0.5);
    float y = floor(tex2D(tex, float2((p.x + 0.5) / 512.0, (p.y + 0.5) / 672.0)).x * 255.0 + 0.5) - 16.0;
    float d = floor(tex2D(tex, float2((c.x + 0.5) / 512.0, (448.5 + c.y) / 672.0)).x * 255.0 + 0.5) - 128.0;
    float e = floor(tex2D(tex, float2((256.5 + c.x) / 512.0, (448.5 + c.y) / 672.0)).x * 255.0 + 0.5) - 128.0;
    float r = y + e + floor((10773.0 * y + 39061.0 * e + 32768.0) / 65536.0);
    float g = y + floor((10773.0 * y - 25675.0 * d - 53279.0 * e + 32768.0) / 65536.0);
    float b = y + 2.0 * d + floor((10773.0 * y + 1129.0 * d + 32768.0) / 65536.0);
    return float4(saturate(float3(r, g, b) / 255.0), 1.0);
}

// ---- F5, etapa 7: a profundidade de um alvo de volta para a EDRAM (os dois restauros do exemplo FastDepthRestore
// do XDK). O vs_copia leva o retângulo; uv é o pixel sobre a largura da textura (zcor.x), no centro do pixel.

// Como cor (modo 1, exato em todos os bits): a superfície de cor posta na mesma base da profundidade da EDRAM recebe os
// bits da textura D24S8 lida como A8B8G8R8. Dentro de cada tile de 80 pixels, as metades de 40 colunas da
// profundidade e da cor estão trocadas: o pixel x da cor é o x + 40 da profundidade na metade esquerda e o x - 40 na
// direita. A amostragem é no ponto, presa na borda.
float4 zcor : register(c7); // x: a largura da textura de profundidade (a do alvo; 1024 sem BT3_ALVO_AREA), y: 1 / x
float4 ps_zcor(float2 uv : TEXCOORD0) : COLOR0 {
    float x = uv.x * zcor.x;
    x += frac(x / 80.0f) < 0.5f ? 40.0f : -40.0f;
    return tex2D(tex, float2(x * zcor.y, uv.y));
}

// Pelo oDepth (modo 2): a textura D24S8 lida como profundidade (no .x) e escrita como profundidade; o stencil não
// volta (o jogo não usa). Exato se a conversão de 24 bits para float e de volta não arredondar diferente: o
// autoteste do boot mede.
struct ZSaida { float4 cor : COLOR0; float z : DEPTH; };
ZSaida ps_zprof(float2 uv : TEXCOORD0) {
    ZSaida s;
    s.cor = 0.0f;
    s.z = tex2D(tex, uv).x;
    return s;
}

// ---- F5, etapa 7 (segunda parte): as passadas nativas (gs_d3d.cpp, nat_*), traduções do dclut.frag e do
// outline.frag do PC. O vs_copia leva o retângulo; as leituras são pelo pixel (VPOS), no ponto e presas na borda.
// Os ids vêm da cópia do alfa do alvo (sIds): o alvo guarda min(A / 0x80, 1), exato de 0 a 0x80 na volta; o que passa
// de 0x7F vira 255, o "nada" (docs/x360/formatos/gs-nativos.md, seção 4).
float4 nat : register(c4);    // tabela: x a fonte (0 a névoa pela profundidade, 1 os ids), y o máximo do z; contorno: z o escuro,
                              // w (720p, etapa 3) o passo ao vizinho em texels da cópia dos ids: um pixel do GS, a escala
float4 natEsc : register(c5); // xy: 1 / tamanho da cópia dos ids (em pixels de saída); zw: 1 / tamanho da textura de profundidade
sampler2D natZ : register(s2);    // a profundidade do alvo (D24S8, a da primeira parte), lida no .x
sampler2D natIds : register(s3);  // a cópia dos ids
sampler2D natClut : register(s4); // a tabela do jogo, 256 x 1, o alfa como gravado (0x80 opaco)

float nat_id(float2 uv) {
    float a8 = tex2Dlod(natIds, float4(uv, 0.0f, 0.0f)).a * 255.0f;
    return a8 >= 254.5f ? 255.0f : floor(a8 * 128.0f / 255.0f + 0.5f);
}

// A tabela do contorno (ObjOutline_BuildClut): 255 é o "nada" (0); senão (id << 3) & 0xFF, com 0 virando 0x80.
float nat_contorno_tab(float2 uv) {
    float id = nat_id(uv);
    float c = id * 8.0f - 256.0f * floor(id * 8.0f / 256.0f); // (sem operadores de bits no ps_3_0)
    return id >= 255.0f ? 0.0f : c == 0.0f ? 128.0f : c;
}

// O contorno (native 1): a aresta onde o valor da tabela daqui passa o de um vizinho; a mistura (REVSUBTRACT, ONE,
// ONE, só RGB) tira o escuro da cor.
// (720p, etapa 3) O pixel daqui é o texel daqui (a cópia dos ids tem o tamanho da imagem na escala); os vizinhos ficam a
// um pixel do GS (nat.w texels) e cada leitura cai no centro de um texel (o floor): na escala 1,5 o vizinho é o texel 2 à
// frente e o 1 atrás, nunca a borda entre dois. Na escala 1, os texels ao lado, como antes.
float4 ps_contorno(float2 vpos : VPOS) : COLOR0 {
    float2 p = floor(vpos) + 0.5f;
    float q = nat_contorno_tab(p * natEsc.xy);
    bool aresta = q > nat_contorno_tab((floor(p + float2(nat.w, 0.0f)) + 0.5f) * natEsc.xy) ||
                  q > nat_contorno_tab((floor(p + float2(0.0f, nat.w)) + 0.5f) * natEsc.xy) ||
                  q > nat_contorno_tab((floor(p - float2(nat.w, 0.0f)) + 0.5f) * natEsc.xy) ||
                  q > nat_contorno_tab((floor(p - float2(0.0f, nat.w)) + 0.5f) * natEsc.xy);
    return float4(aresta ? nat.zzz : 0.0f, 0.0f);
}

// A passada de tabela (native 3): o byte (a névoa pela profundidade ou o id) pela tabela do jogo; a mistura e a
// máscara de escrita vêm da chave do pipeline. A conta da névoa é a do PC (lida do código do jogo, nunca conferida
// no console): 0 para z >= 0xFFA8, senão 255 - z / 256.
float4 ps_tabela(float2 vpos : VPOS) : COLOR0 {
    float2 f = floor(vpos) + 0.5f;
    float z = tex2Dlod(natZ, float4(f * natEsc.zw, 0.0f, 0.0f)).x * nat.y;
    float id = nat_id(f * natEsc.xy);
    float iz = z >= 65448.0f ? 0.0f : clamp(255.0f - floor(z / 256.0f), 0.0f, 255.0f);
    float idx = nat.x < 0.5f ? iz : id;
    float4 c = tex2Dlod(natClut, float4((idx + 0.5f) / 256.0f, 0.5f, 0.0f, 0.0f));
    return float4(c.rgb, saturate(c.a * 255.0f / 128.0f));
}

// (F5, etapa 8, 720p, retomada: BT3_OTIM_NEVOA) A passada de tabela com uma fonte só: o ps_tabela lê a profundidade e os
// ids e escolhe pelo nat.x; estes leem só a fonte do desenho (nat_tabela_passa escolhe), com as mesmas contas.
float4 tabela_cor(float idx) {
    float4 c = tex2Dlod(natClut, float4((idx + 0.5f) / 256.0f, 0.5f, 0.0f, 0.0f));
    return float4(c.rgb, saturate(c.a * 255.0f / 128.0f));
}
float4 ps_tabela_z(float2 vpos : VPOS) : COLOR0 {
    float2 f = floor(vpos) + 0.5f;
    float z = tex2Dlod(natZ, float4(f * natEsc.zw, 0.0f, 0.0f)).x * nat.y;
    return tabela_cor(z >= 65448.0f ? 0.0f : clamp(255.0f - floor(z / 256.0f), 0.0f, 255.0f));
}
float4 ps_tabela_ids(float2 vpos : VPOS) : COLOR0 {
    float2 f = floor(vpos) + 0.5f;
    return tabela_cor(nat_id(f * natEsc.xy));
}

// ---- programas de vértice da VU1, família vu0 (F5, etapa 6): tradução de port/src/gs/shaders/vu0.vert
// Usada pelos programas 0, 1, 2a/2b, 7 e 8 (camadas 0 a 5 em misc.w). O pixel shader é o ps_gsz acima (ps_gs com
// BT3_CORTE=0).

// pos: xyz e o peso em w; nrm: a normal (ou a cor por vértice nas camadas 3 e 4); st: s, t, 1. Três FLOAT4, passo de 48
struct Vu0Entrada { float4 pos : POSITION; float4 nrm : NORMAL; float4 st : TEXCOORD0; };

// c0..c3 são do pixel shader: o vetor começa em c16. Layout da struct C Vu0Uniform (std140), sem tipo matriz do HLSL
// (evita a ambiguidade de linha e coluna): cada matriz são 4 COLUNAS seguidas.
//   [0..3] boneA, [4..7] boneB, [8] pivotA, [9] pivotB, [10..13] screen, [14] light, [15] color0, [16] color1,
//   [17] misc (x, y: XYOFFSET; z: máximo da profundidade; w: camada), [18] light2
float4 vu0c[19] : register(c16);

#define VU0_BONEA 0
#define VU0_BONEB 4
#define VU0_SCREEN 10
// mat4 M * vec4 v = M0*v.x + M1*v.y + M2*v.z + M3*v.w, com Mk a coluna k
#define VU0_M4(b, v) (vu0c[(b) + 0] * (v).x + vu0c[(b) + 1] * (v).y + vu0c[(b) + 2] * (v).z + vu0c[(b) + 3] * (v).w)
// mat3(M) * n = M0.xyz*n.x + M1.xyz*n.y + M2.xyz*n.z
#define VU0_M3(b, n) (vu0c[(b) + 0].xyz * (n).x + vu0c[(b) + 1].xyz * (n).y + vu0c[(b) + 2].xyz * (n).z)

// A posição de recorte das três famílias: x, y e w idênticos ao GLSL (+Y para cima, o HALFPIXELOFFSET do dispositivo
// já faz o papel do meio pixel). A profundidade (F5, etapa 7, segunda parte): o PC desliga o corte por profundidade
// (depth clamp) e prende o z em 0..1 por fragmento; o 360 não tem como desligar o corte. Antes, o z era preso em 0..w
// por vértice: um triângulo com um vértice atrás da câmera (w < 0, z preso em w) e outro na frente com z < w era
// cortado onde o z interpolado zera, bem antes de w = 0, e o chão perto da câmera baixa sumia em degraus seguindo os
// ladrilhos (a rodada da primeira parte da etapa 7). Agora (corte.x = 1, o padrão; BT3_CORTE=0 volta ao de antes) o z
// de recorte é w - CORTE_W: dentro de 0..w para todo w >= CORTE_W, então o único corte em z é o plano w = CORTE_W,
// o recorte pelo w que o PC faz (o x e o y continuam cortados pelo -w..w). A profundidade de verdade, z / w, vai em
// zw e o ps_gsz a escreve por pixel, presa em 0..1: o mesmo resultado do depth clamp.
struct VuSaida { float4 pos : POSITION; float4 cor : COLOR0; float3 stq : TEXCOORD0; float2 zw : TEXCOORD1; };
float4 corte : register(c15); // x: 1 o recorte pelo w com a profundidade por pixel (ps_gsz); 0 o z preso por vértice (ps_gs)
#define CORTE_W (1.0f / 1024.0f)
void vu_pos(inout VuSaida s, float4 sc, float4 misc) {
    float zr = sc.z / misc.z;
    s.pos = float4((sc.x - misc.x * sc.w) * recorte.x - sc.w, sc.w - (sc.y - misc.y * sc.w) * recorte.y,
                   corte.x != 0.0f ? sc.w - CORTE_W : clamp(zr, 0.0f, sc.w), sc.w);
    s.zw = float2(zr, sc.w);
}

VuSaida vs_vu0(Vu0Entrada e) {
    VuSaida s;
    float4 pivotA = vu0c[8], pivotB = vu0c[9];
    float4 light = vu0c[14], color0 = vu0c[15], color1 = vu0c[16], misc = vu0c[17], light2 = vu0c[18];
    float w = misc.w == 4.0f ? 1.0f : e.pos.w; // camada 4 (destroços, rígido): a 4ª palavra é um sinalizador, não um peso
    float3 pa = VU0_M4(VU0_BONEA, float4(e.pos.xyz - pivotA.xyz, 1.0f)).xyz;
    float3 pb = VU0_M4(VU0_BONEB, float4(e.pos.xyz - pivotB.xyz, 1.0f)).xyz;
    float4 sc = VU0_M4(VU0_SCREEN, float4(lerp(pb, pa, w), 1.0f));
    // Programas 2a/2b: a matriz da câmera da sombra é ortográfica com w constante NEGATIVO (medido: -862). O PS2 só
    // divide por ele; a GPU cortaria tudo como "atrás do olho". O mesmo ponto com w > 0:
    if (misc.w == 2.0f && sc.w < 0.0f) sc = -sc;
    vu_pos(s, sc, misc);
    if (misc.w == 5.0f) {
        // programa 1, camada 1: a segunda textura do modelo lida pela direção da normal num quadro alinhado à câmera
        // (uma matriz só, sem mistura entre os ossos): (u, v) = 0.5 + 0.5 * (M * (n, 1)).xy
        float4 n1 = float4(e.nrm.xyz, 1.0f);
        s.cor = color1 / 255.0f;
        s.stq = float3(dot(light, n1) * 0.5f + 0.5f, dot(light2, n1) * 0.5f + 0.5f, 1.0f);
    } else if (misc.w >= 3.0f) {
        // programas 8 e 7: a cor de cada vértice (floats 0..255 na segunda quadword); o 7 leva o alfa da malha
        s.cor = clamp(floor(float4(e.nrm.rgb, misc.w == 4.0f ? color0.a : e.nrm.a)), 0.0f, 255.0f) / 255.0f;
        s.stq = float3(e.st.xy, 1.0f);
    } else if (misc.w != 1.0f) {
        s.cor = color0 / 255.0f;
        s.stq = float3(e.st.xy, 1.0f);
    } else {
        float na = dot(light.xyz, VU0_M3(VU0_BONEA, e.nrm.xyz)), nb = dot(light.xyz, VU0_M3(VU0_BONEB, e.nrm.xyz));
        s.cor = color1 / 255.0f;
        s.stq = float3((lerp(nb, na, w) + light.w) * 0.5f + 0.5f, 0.0f, 1.0f);
    }
    return s;
}

// ---- programas de vértice da VU1, famílias vu4 (o estágio, programa 4) e vu6 (a sombra no chão, programa 6) (F5,
// etapa 6, segunda parte): tradução de port/src/gs/shaders/vu4.vert e vu6.vert, com as mesmas entradas, constantes e
// convenções do vs_vu0 (o recorte pelo w de vu_pos). O pixel shader é o ps_gsz.


// Tradução de port/src/gs/shaders/vu4.vert (o estágio, programa 4): só usa screen em [10..13] e misc em [17]. A cor
// vem em e.nrm (segunda quadword, floats 0..255) e o st segue com q = 1. O recorte de tiras da VU fica com a GPU.
VuSaida vs_vu4(Vu0Entrada e) {
    VuSaida s;
    float4 misc = vu0c[17];
    float4 sc = VU0_M4(VU0_SCREEN, e.pos);
    vu_pos(s, sc, misc);
    s.cor = clamp(floor(e.nrm), 0.0f, 255.0f) / 255.0f;
    s.stq = float3(e.st.xy, 1.0f);
    return s;
}

#define VU6_SHADOWCAM 0

// Tradução de port/src/gs/shaders/vu6.vert (a sombra no chão, programa 6): shadowCam em [0..3], scale.x em [8],
// texScale.xy em [9], screen em [10..13], misc em [17]. A cor vem em e.nrm; a terceira quadword não é usada.
VuSaida vs_vu6(Vu0Entrada e) {
    VuSaida s;
    float4 scale = vu0c[8], texScale = vu0c[9];
    float4 misc = vu0c[17];
    float4 p = float4(e.pos.xyz, 1.0f);
    float4 sc = VU0_M4(VU0_SCREEN, p);
    float2 st = (VU0_M4(VU6_SHADOWCAM, p).xy * scale.x + 1.0f) * 0.5f;
    vu_pos(s, sc, misc);
    s.cor = clamp(floor(e.nrm), 0.0f, 255.0f) / 255.0f;
    s.stq = float3(st * texScale.xy, 1.0f);
    return s;
}

// ---- (pendência 28, BT3_TOON_UNICO) as duas camadas do programa 0 num desenho só (toon_par e desenha_vu_toon no
// gs_d3d.cpp; o modelo das contas e do critério: port/x360/tools/teste_toon.c). Uma parte do lutador sai em dois desenhos
// com a mesma geometria: A (camada 0, a textura do modelo, contexto 1) escreve a cor da fonte e B (camada 1, a rampa do
// toon endereçada pela luz, contexto 2) a subtrai do que A deixou (ALPHA_2 0x62: Cd - Cs). O vs_vu0_toon dá as entradas
// das duas: a posição, a cor e o uv de A pelo vs_vu0 com o uniforme de A (misc.w 0; o de B só difere no misc.w, e a posição
// do vs_vu0 não depende dele entre 0 e 1), e a cor e o uv de B pelo texto do ramo da camada 1. O ps_gsz_toon calcula cada camada como o
// ps_gsz_tex (o gs_rapido) a calcularia e devolve o que a sequência deixaria no alvo de 8 bits: A quantizado como o alvo
// o guarda, menos B quantizado, preso em 0 (o REVSUBTRACT de fator 1 do D3D), com o alfa de A (B não escreve alfa).
// O vs_vu0, o ps_gsz_tex e o resto do arquivo ficam como estavam.
struct VuSaidaToon { float4 pos : POSITION; float4 cor : COLOR0; float3 stq : TEXCOORD0; float2 zw : TEXCOORD1;
                     float4 corB : COLOR1; float3 stqB : TEXCOORD2; };
VuSaidaToon vs_vu0_toon(Vu0Entrada e) {
    // (o vs_vu0 inteiro, com o uniforme de A: o fxc dá a posição e as saídas de A com as mesmas instruções do vs_vu0, conferido
    // na listagem do microcódigo; escrita à parte, a posição saía com as somas em outra ordem)
    VuSaida s = vs_vu0(e);
    VuSaidaToon o;
    float4 light = vu0c[14], color1 = vu0c[16], misc = vu0c[17];
    float w = misc.w == 4.0f ? 1.0f : e.pos.w;
    o.pos = s.pos;
    o.cor = s.cor;
    o.stq = s.stq;
    o.zw = s.zw;
    // camada 1 (B): o ramo misc.w == 1 do vs_vu0
    float na = dot(light.xyz, VU0_M3(VU0_BONEA, e.nrm.xyz)), nb = dot(light.xyz, VU0_M3(VU0_BONEB, e.nrm.xyz));
    o.corB = color1 / 255.0f;
    o.stqB = float3((lerp(nb, na, w) + light.w) * 0.5f + 0.5f, 0.0f, 1.0f);
    return o;
}

// As constantes e a textura da camada B (as de A são as do gs_pixel: c0, c1 e s0). Só o ps_gsz_toon as lê.
float4 modoB : register(c10); // o modo (c0) de B
float4 miscB : register(c11); // o misc (c1) de B
sampler2D texB : register(s5);

// O gs_rapido com textura (o texto dele), lendo a camada B
float4 gs_rapido_b(float4 cor, float3 stq) {
    float k = 255.0f / 128.0f;
    float3 rgb = cor.rgb;
    float a = cor.a * k;
    float4 t = tex2D(texB, stq.xy / stq.z);
    t.a *= k;
    if (modoB.y == 0.0f) {
        rgb = t.rgb * cor.rgb * k;
        if (modoB.z != 0.0f) a = t.a * a;
    } else if (modoB.y == 1.0f) {
        rgb = t.rgb;
        if (modoB.z != 0.0f) a = t.a;
    } else {
        rgb = t.rgb * cor.rgb * k + cor.aaa;
        if (modoB.z != 0.0f) a = (modoB.y == 2.0f) ? t.a + a : t.a;
    }
    if (miscB.z != 0.0f) {
        a = 1.0f;
    }
    return float4(saturate(rgb), saturate(a));
}

// A composição (a mesma conta no ps_gsz_toon e no autoteste, ps_toon_f): o alvo guarda o byte mais perto (x * 255 + 0,5
// truncado, a regra do D3D para UNORM); B sai da cor guardada, presa em 0. O resultado é um byte exato sobre 255.
float4 toon_compoe(float4 a, float4 b) {
    float3 qa = floor(a.rgb * 255.0f + 0.5f);
    float3 qb = floor(b.rgb * 255.0f + 0.5f);
    return float4(max(qa - qb, 0.0f) / 255.0f, a.a);
}

struct GsPixelToon { float4 cor : COLOR0; float3 stq : TEXCOORD0; float2 zw : TEXCOORD1; float4 corB : COLOR1; float3 stqB : TEXCOORD2; };
GsSaidaZ ps_gsz_toon(GsPixelToon e) {
    GsSaidaZ s;
    s.cor = toon_compoe(gs_rapido(e.cor, e.stq, true), gs_rapido_b(e.corB, e.stqB));
    s.z = saturate(e.zw.x / e.zw.y);
    return s;
}

// O autoteste do BT3_TOON_UNICO (toon_autoteste no gs_d3d.cpp): num quadrado de 256 x 256, o valor de A e o de B de cada
// pixel; o par varre o intervalo de dois jeitos (R e G) e, no azul, fica perto do meio de um byte (a 1/4096 de byte por
// coluna; a coluna 128 é o meio exato). O ps_toon_a e o ps_toon_b vão com as misturas de verdade de A e de B; o ps_toon_q
// é A quantizado pela conta do shader (a regra do arredondamento sozinha); o ps_toon_f é a composição.
float4 toon_ta(float2 vpos) {
    float2 p = floor(vpos);
    float i = p.y * 256.0f + p.x;
    return saturate(float4(i / 65535.0f, (p.x * 256.0f + p.y + 0.5f) / 65536.0f, (p.y + 0.5f + (p.x - 128.0f) / 4096.0f) / 255.0f,
                           i / 65535.0f));
}
float4 toon_tb(float2 vpos) {
    float2 p = floor(vpos);
    return saturate(float4((p.x * 256.0f + p.y) / 65535.0f, (p.y * 256.0f + p.x + 0.5f) / 65536.0f,
                           (p.x + 0.5f + (p.y - 128.0f) / 4096.0f) / 255.0f, 1.0f));
}
float4 ps_toon_a(float2 vpos : VPOS) : COLOR0 {
    return toon_ta(vpos);
}
float4 ps_toon_b(float2 vpos : VPOS) : COLOR0 {
    return toon_tb(vpos);
}
float4 ps_toon_q(float2 vpos : VPOS) : COLOR0 {
    float4 a = toon_ta(vpos);
    return float4(floor(a.rgb * 255.0f + 0.5f) / 255.0f, a.a);
}
float4 ps_toon_f(float2 vpos : VPOS) : COLOR0 {
    return toon_compoe(toon_ta(vpos), toon_tb(vpos));
}
