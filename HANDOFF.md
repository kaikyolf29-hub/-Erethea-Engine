# Erethea Engine: notas de passagem

Escrito em 22/11/2026 e atualizado a cada PR (última vez em 28/11/2026, nas correções do MCP pedidas pelo teste noturno). Uma sessão nova
do Claude (Claude Code na web ou no computador) lê este arquivo, o `CLAUDE.md` e
o `erethea/README.md` e segue até a engine ficar pronta, sem precisar perguntar
nada ao Kaiky. As regras de trabalho estão no `CLAUDE.md`; aqui ficam o estado,
as decisões já tomadas e o passo a passo até o fim.

## Como começar (cole isto na conta nova)

Antes, conecte o GitHub na conta nova com um login que possa escrever no
repositório (`kaikyolf29-hub`, o dono, ou `kaikydev1-jpg`, colaborador) e abra
uma sessão do Claude Code no repositório `kaikyolf29-hub/-Erethea-Engine`.
Depois cole:

```text
Você vai continuar a Erethea Engine, o fork da Godot do repositório
kaikyolf29-hub/-Erethea-Engine. Leia primeiro o HANDOFF.md (na raiz do main;
se um PR aberto do Claude mexe no HANDOFF.md, o do branch dele é mais novo),
depois o CLAUDE.md e o erethea/README.md. A Erethea já foi lançada (veja os
releases no GitHub e o "Estado" no começo do HANDOFF.md): continue a partir dos
"Próximos passos" desse Estado, na ordem. Se eu mandar o relatório do meu
teste (erethea/TESTE_DO_CRIADOR.md), corrija primeiro o que ele apontar.
Trabalhe sozinho: um PR pequeno por tarefa, testes passando antes do merge, e
você mesmo faz o merge no main quando o CI inteiro passar (nunca com o CI
vermelho). Versões novas saem pelo workflow "🔥 Erethea Release" rodado à mão
no main com a versão e "publish" (erethea/README.md, "Lançar uma versão").
Não me peça para testar versões intermediárias: eu só testo o instalador.
Só me chame para decisões que mudam o plano ou para coisas que só eu posso
fazer (contas, pagamentos, placa de vídeo). Fale comigo em português do
Brasil. Ao terminar cada PR, atualize o HANDOFF.md com o que mudou.
```

Na conta nova, as sessões do Claude Code desta conta (inclusive as sessões
Sonnet que ajudavam em paralelo) e os lembretes agendados não existem: os PRs
abertos ficam no GitHub, e quem continua termina cada um (veja o "Estado",
logo abaixo). A conversa em si não passa de uma conta para outra; o que
importa dela está neste arquivo.

## Estado em 25/11, noite: 1.0.0 lançada (leia antes de tudo)

O trabalho voltou em 25/11 numa conta nova (a anterior é a da Fornalha 3D).
**A Erethea 1.0.0 saiu em 25/11**: release `v1.0.0`
(https://github.com/kaikyolf29-hub/-Erethea-Engine/releases/tag/v1.0.0), com o
`erethea-setup-x86_64.exe` (102,6 MB, SHA-256
`233825ec8ce5fb47a6f1f714924435e752a050e3b677834ccf82e09196578ee0`), compilado
do `main` em `f503067` pela rodada 45694563421 do `🔥 Erethea Release` (a
compilação levou 59 min, contra 42 no ensaio). Agora o Kaiky testa no PC dele seguindo o
`erethea/TESTE_DO_CRIADOR.md`.

- **No `main`** (além do que a tabela das fases lista): #31 prévia com
  LibGodot (o 0xE0464645 era o fail fast do CoreMessaging, corrigido em
  `winrt_utils.cpp` e `libgodot_windows.cpp`, vale propor à Godot), #34
  sombras do sol por ray tracing, #35 sombras dos personagens com esqueleto,
  #36 escolha por placa, #37 e #45 sombra de contato (ligada sozinha pela
  placa), #38, #42 e #50 terreno partes 1 a 3, #39 pele que segue a
  superfície, #40 cabelo fio a fio, #43 projetos da Fornalha com as
  configurações da Erethea, #44 materiais do glTF que a Godot ignora, #46
  cascatas do sol no mundo da Fornalha, #47 texturas dos modelos da Fornalha
  comprimidas, #48 teste sem ray tracing no WARP, #49 ProcDump no teste da
  janela, #41 geometria densa (Fase 5), #52 opção *publish* do workflow de
  release, #54 ponte com a Fornalha de 26/11 (mapa pelo `montar.gd`,
  `monta_cenas` certo, grupo `personagens`), #55 roteiro do teste com a
  Fornalha de 26/11, #56 servidor MCP ligado sozinho nos projetos da Fornalha.
  **Release `v1.0.1`** (com o #54) publicado em 26/11 às 06:17 UTC, do `main`
  em `e281105` (instalador de 102,6 MB, SHA-256
  `35af1052a6f8b1244ad0fdf210df9379e6b324657fc24b8babb75cba9a45d0ad`).
  **Release `v1.0.2`** (com o #56) publicado às 07:40 UTC, do `main` em
  `82a59dd` (instalador de 102,7 MB, SHA-256
  `82f5b737ea80a519c596f159d445eb2a2e01f1354e79697c0b00c7f63d286f9f`). É a
  versão para o teste do Kaiky; a 1.0.1 instalada avisa dela e atualiza.
- **Fornalha conferida em 26/11** (branch `claude/eloquent-brahmagupta-75ilfh`,
  15 commits depois do padrão): a Erethea virou a engine principal dela, que
  ganhou a bancada de mapa (`World/mapa`), cenas curtas (`CenasCurtas`) e roda
  o `--agent-test` da Erethea junto com o teste dela. Três falhas da ponte,
  corrigidas no #54: (1) com o editor aberto, o
  mapa sumia (a montagem em C++ só conhece o blockout; agora ela roda o
  `montar.gd` do projeto quando há `World/mapa/mapa.json`); (2) o
  `monta_cenas` do "ola" era `true` mesmo quando a Erethea não ia montar, e
  ninguém montava; (3) os personagens montados pela Erethea não tinham o grupo
  `personagens` nem o `fornalha_id`, então a fala e as cenas curtas não os
  achavam. Pedidos 10 a 12 para a Fornalha em "Pedidos para a Fornalha". A
  montagem em C++ (mundo do blockout) continua diferente do `montar.gd` em
  detalhes de ambiente (SSIL, SDFGI e névoa volumétrica, que o preset de
  qualidade da Erethea decide); se a Fornalha mudar mais a montagem, prefira
  rodar o `montar.gd` a copiar. Num PR seguinte, o servidor MCP do editor
  passou a ligar sozinho nos projetos da Fornalha (o `AGENTS.md` dela manda a
  IA usar a porta 11481; antes, só ligado à mão), com
  `editor/erethea_fornalha/mcp_server` para desligar.
- **Fornalha, rodada de 27/11** (o Kaiky colou a mensagem dela; a Fornalha
  já exporta o cabelo fio a fio como linhas, `fisica.gd` monta o
  `EretheaHairStrands` e esconde os cards quando o render não é anime):
  **pedido 7**, coroa do cabelo fio a fio quase preta perto da risca no
  Compatibility. Causa da Godot: o `drivers/gles3/shaders/skeleton.glsl` lia a
  tangente da posição 2, que a malha nunca liga (a tangente vai junto da
  normal, na posição 1), então toda malha com esqueleto ficava com a mesma
  tangente no Compatibility; as fitas abriam de lado, metade virada para trás,
  e a luz de dois lados invertia a normal dessas. O sinal negativo da
  binormal também era lido errado. Corrigido no PR do pedido 7 (trechos
  `// Erethea:`; vale propor à Godot, que ainda tem o defeito no `master`), e
  o teste `hair_strands` ganhou a luz de cima contra a de baixo e a tangente
  com e sem esqueleto, rodando também no Compatibility no CI (provado que
  falha sem cada parte da correção; PR #62). **Release `v1.0.3`** publicado
  em 28/11 às 00:08 UTC, do `main` em `140187d` (rodada 46081235715;
  instalador de 102,7 MB, SHA-256
  `7d93e40822fc3d125a6316cbfce4ecedc129cabff8236e1aaf1e146067b12d11`); é a
  versão para o teste do Kaiky e o teste conjunto com a Fornalha. O pedido 6
  (visual anime) segue para depois do teste do Kaiky; resposta para a
  Fornalha em "Pedidos para a Fornalha".
- **Teste noturno de 28/11** (Kaiky e Fornalha juntos, RX 580, Erethea 1.0.3;
  relatórios `RELATORIO_ERETHEA.md` e `RELATORIO.md` enviados pelo Kaiky):
  quase tudo funcionou (ponte, `montar.gd`, `--agent-test`, 22 ferramentas do
  MCP, cabelo de frente). Ordem fixada pelo Kaiky: **1)** corrigir as falhas da
  Erethea do relatório e lançar (virou a primeira 4.8 beta, abaixo); **2)** reflexos por ray tracing (ele
  insiste que não seja esquecido) e o pacote de IA: `run_script` no MCP com
  desfazer (o contrato da Fornalha já espera esse nome; ao lançar, mandar a ela
  o nome, os argumentos e o retorno exatos), animação por texto no editor com o
  esqueleto `fornalha-jogo-1` e cena inteira montada pelo agente e conferida
  por captura (resposta da Fornalha no arquivo do projeto
  `erethea-wip/fornalha-resposta-pacote-ia-27-11.md`); **3)** pedidos da versão
  definitiva: página com um botão que baixa e instala, progresso e erros em
  português em cada botão de instalar, baixar ou preparar (com os
  pré-requisitos antes do clique), versão da Erethea com data e código da
  build na janela (sem mudar o `4.8.beta` nem o `--version` da Godot) e a logo
  nítida de 16 a 48 px (traço mais grosso, `.ico` com vários tamanhos, arte em
  alta no splash e no gerenciador de projetos; o desenho fica). A assinatura
  segue desligada até o Kaiky pagar.
  - **Feito (#64, MCP, 28/11):** (a) o MCP derrubava conexões reaproveitadas
    (keep-alive, que o PowerShell e o .NET usam): o `poll()` lia a hora uma vez
    e a leitura do pedido gravava uma hora mais nova, e a subtração sem sinal
    dava a volta e fechava a conexão logo depois de responder; aqui caíam 69 de
    3000 pedidos, e com o editor ocupado (abrindo e importando) muito mais.
    Agora nenhum, e o servidor avisa `Keep-Alive: timeout=110`. (b) Durante uma
    importação, o diálogo de progresso roda o laço do editor e o servidor
    respondia no meio dela: agora as ferramentas que mexem em cenas e recursos
    respondem `"busy": "importing"` (só com janela; sem janela o editor imprime
    o progresso e os pedidos esperam), `get_editor_state` e `/status` dizem
    `importing`, e o `poll()` não roda de novo dentro de uma ferramenta. (c)
    `create_node` instancia modelos importados como cena (`.glb`, `.gltf`,
    `.fbx`), com erro claro para o que ainda não foi importado ou não é cena.
  - **Feito (#65, importação, 28/11):** com o editor aberto, um arquivo que
    mudou nos últimos 2 s não é importado na hora; o editor procura de novo um
    segundo depois (até 30 vezes seguidas). Fica no
    `editor/file_system/editor_file_system.cpp` (trechos `// Erethea:`), então
    vale para toda procura (aviso da Fornalha, `rescan_files`, foco da janela),
    menos a primeira e o `--import`. Correção genérica: vale propor à Godot. O
    teste do MCP grava um `.gltf` em duas metades e falha sem a correção
    (`glTF: Error parsing .gltf JSON data`).
  - **Feito (#66, cabelo, 28/11):** as duas falhas do cabelo fio a fio
    reproduzidas numa cabeça em tamanho real (12 mil fios de 0,7 mm sobre uma
    camada escura; experimento fora do repositório, as medidas estão no
    `erethea/README.md`, "Cabelo fio a fio"). Normal da casca nunca para baixo
    (o cabelo pendurado olhava para o chão), `backlight` passou a funcionar (a
    Godot ignora `BACKLIGHT` com `light()` próprio), brilho do céu fraco
    (`SPECULAR` 0,35) e raiz mais larga (`root_width`, 2 por padrão). De costas,
    na sombra, a metade de baixo foi de 11 para 19 de 255. O anime usa os cards
    da Fornalha: as manchas retas e o escuro dele são do shader dela (dizer à
    Fornalha na próxima rodada, junto com escurecer a camada de baixo e tirar o
    brilho dela, que aparece nas falhas da coroa).
  - **Feito (#67, conferência pelo MCP, 28/11):** `get_scene_tree` com
    `include_instances` desce nas cenas e modelos instanciados (nós marcados
    `in_instance`, só leitura; `get_node_properties` lê, `set_node_properties`
    recusa), e todo `AnimationPlayer` traz `animations` e todo `Skeleton3D`
    traz `bones` (os critérios `animacoes_ligadas` e `esqueleto_bate` da
    Fornalha agora dá para medir). `take_screenshot` aceita `camera_position`
    e `camera_target` (vista 3D do editor, sem suavização, a vista fica lá).
    `run_test` sem janela põe `note` no relatório dizendo que não desenhou, e
    pedir `screenshots` já roda com janela. Quando sair, dizer à Fornalha os
    nomes exatos (`include_instances`, `in_instance`, `animations`, `bones`,
    `camera_position`, `camera_target`, `note`). No mesmo PR, outra correção
    genérica no `editor_file_system.cpp` (vale propor à Godot): a hora de uma
    pasta conta segundos inteiros, então um arquivo criado numa pasta no mesmo
    segundo de uma procura nela deixava a pasta com a hora que a procura viu, e
    as procuras seguintes pulavam a pasta: o modelo nunca era importado, nem
    com `rescan_files` (apareceu no teste do `run_script`, depois de um script
    mexer no editor). Agora uma pasta que mudou nos últimos 2 s é lida de novo
    na procura seguinte, um segundo depois (com o mesmo limite de 30 vezes dos
    arquivos, e não na primeira procura). O teste do MCP cria o arquivo nesse
    mesmo segundo e falha sem a correção. E o teste do terreno da importação da
    Fornalha desliga a construção automática: ela corria contra o
    `build_fornalha_scenes` do teste (falhou duas vezes seguidas aqui).
  - **Número da versão (decidido pelo Kaiky em 28/11, sem 1.0.4):** o
    número público segue o da Godot em que a Erethea se baseia. A primeira é a
    `v4.8.0-beta.1`, a segunda feita sobre a Godot 4.8 beta é a
    `v4.8.0-beta.2`, e assim por diante; quando a Godot 4.8 estável sair e a
    Erethea passar para ela, vem a `v4.8.0`. O contador (`.1`, `.2`) só
    aparece onde a máquina precisa (tag, nome da compilação, comparação do
    atualizador). As pessoas veem o nome curto, **"Erethea 4.8 beta"**, com a
    data e o código da compilação ao lado: na janela do editor (botão da
    versão no canto), no título do release (por exemplo `Erethea Engine 4.8 beta ·
    2026-11-28 · 0415c19f9`), no instalador e no aviso de atualização. O
    identificador interno da Godot (`4.8.beta`, `--version`) não muda. Como
    a 1.0.3 é estável e o modo automático do atualizador pula versões com
    traço, ela não oferece a 4.8 beta: o Kaiky escolheu baixar o instalador
    uma vez, por cima da 1.0.3 (sem versão-ponte). Detalhes em
    `erethea/README.md`, "Lançar uma versão".
  - **Parte 1 feita (29/11):** o #68 entrou e a `v4.8.0-beta.1` saiu
    (release "Erethea Engine 4.8 beta · 2026-11-29 · 2058706d6", instalador
    `erethea-setup-x86_64.exe` no `latest`). O Kaiky recebeu o link para
    instalar por cima da 1.0.3.
  - **Agrupamento (Kaiky, 29/11):** o que falta vai em 3 PRs, com um commit
    por tarefa em cada: (1) reflexos (#69); (2) pacote de IA (`run_script`,
    `create_animation`, `check_scene`); (3) logo e etapa final (português,
    progresso da atualização, templates de exportação, página de download).
  - **Parte 2, `run_script` (PR do pacote de IA):** ferramenta `run_script`
    (`source` ou `path`; linhas soltas com `scene` e `return`, `EditorScript`,
    ou `extends SceneTree` num processo separado como o `--script`), e as
    ferramentas `undo` e `redo`. O desfazer vem de uma foto antes da execução
    (`modules/erethea_mcp/editor/erethea_mcp_script_runner.cpp`): arquivos de
    texto e recurso até 8 MB e os nós da cena aberta (propriedades guardadas,
    pai, nome; um `PackedScene` para refazer nós que o script liberou). Quando
    sair, mandar à Fornalha: nome `run_script`, argumentos `source` ou `path`,
    e a resposta (`form`, `output`, `errors`, `returned`, `files`,
    `files_not_undoable`, `nodes`, `scenes_reloaded`, `undo`, `exit_code`).
  - **Parte 2, animação por texto (PR do pacote de IA):** ferramenta `create_animation`
    (`modules/erethea_mcp/editor/erethea_mcp_animation_tools.cpp`): o agente
    dá poses-chave por osso (`rotate` em graus nos eixos do personagem,
    `point` para uma direção, `twist`, `move` em metros, `rest`) e a Erethea
    monta a `Animation` (cúbica, laço fechado), grava o `.tres`, põe no
    `AnimationPlayer` do personagem (com desfazer) e grava um clipe `.glb` em
    `res://.erethea/clips/<modelo>/`, com o pedido pronto do `apply_motion` da
    Fornalha (`fornalha` na resposta). Eixos vêm dos nomes dos ossos
    (`_l`/`_r`, Left/Right). `take_screenshot` com `character`, `animation` e
    `times` tira uma captura por instante da pose (até 8, só com janela) e
    devolve a pose do personagem depois. Testada sem e com janela no teste do
    MCP (humanoide de 19 ossos, aceno, braço levantado).
  - **Parte 2, cena inteira conferida pelo agente (PR do pacote de IA):** ferramenta
    `check_scene` (`modules/erethea_mcp/editor/erethea_mcp_scene_check.cpp`)
    que lê o `ai/contrato_da_engine.json` da Fornalha e mede a cena (aberta ou
    lida do arquivo, descendo nas instâncias): `personagens_presentes`,
    `animacoes_ligadas`, `esqueleto_bate` (ossos do tipo, dedos por mão,
    trilhas com ossos que existem), `objetos_presentes`, `mapa_montado` (chão
    cobrindo o mapa de `tamanho_m`, 21 × 21 pontos, buracos listados); `estilo`,
    `referencia` e `sem_erros` vêm com `ok: null` e a chamada a fazer.
    `take_screenshot` ganhou `save_to` (PNG do projeto em tamanho cheio, um por
    segundo com poses) para o `check_style` e o `compare_reference` da Fornalha,
    que leem arquivo. Quando sair, mandar à Fornalha: `check_scene` (`scene`,
    `contract`; resposta `criteria` com `id`, `asks`, `ok`, `next`, e `passed`,
    `failed`, `to_measure`, `summary`) e `save_to`.
  - **Partes 2 e 3 feitas (29/11):** entraram o #69 (reflexos), o #70
    (pacote de IA) e o #71 (logo nítido, editor em português, progresso da
    atualização, templates de exportação e página de download em
    `https://kaikyolf29-hub.github.io/-Erethea-Engine/`, publicada pelo
    `erethea_site.yml`). A `v4.8.0-beta.2` sai do `main` com os três. O recado
    para a Fornalha com as ferramentas novas está nos arquivos do projeto
    (`erethea-wip/para-fornalha-pacote-ia-29-11.md`). Falta só o que depende
    do Kaiky: a assinatura (conta paga) e os testes nas placas de referência.
- **Fornalha, recado de 30/11 (issue #4 dela: captura por vídeo e correção
  de contato; Fornalha 0.1.3).** Escrito pela sessão da Fornalha a pedido do
  Kaiky, para as duas atualizarem juntas. **Nada muda do lado da Erethea**:
  caminhos, argumentos, o `montar.gd` e o contrato
  (`ai/contrato_da_engine.json`) continuam iguais, e nenhum nome de osso
  mudou.
  - Ferramentas novas no MCP da Fornalha (52 no total): `fix_contact`
    (Kimodo MotionCorrection da NVIDIA, Apache-2.0: trava pé e mão no chão
    por intervalo, com chão plano ou em níveis) e `capture_motion` (GEM-X +
    SOMA-X da NVIDIA: o vídeo de uma pessoa com a câmera parada vira
    animação no esqueleto do personagem). O `import_motion` ganhou a fonte
    `video`, com o modelo no recibo.
  - O que chega à Erethea é o de sempre: animações dentro do `.glb` do
    personagem, nos esqueletos `fornalha-jogo-1` (humano) e agora também
    `fornalha-forja-1` (personagem estilizado).
  - Arquivos novos no projeto, que a Erethea pode ignorar:
    `Motion/video-gem-x/<clipe>.bvh`, `<clipe>.contatos.json`, uma cópia do
    vídeo e `capturas.json` (clipe → personagem e animação). A captura
    original guardada antes da correção fica em `Characters/<id>/.contato/`
    (pasta com ponto, que a engine não olha). O `<clipe>.contatos.json` é
    `{"fps", "quadros", "intervalos": {"pe_e", "pe_d", "mao_e", "mao_d"}}`,
    com os intervalos de quadros (30 qps) em que cada pé e cada mão estão no
    chão.
  - Sugestão opcional, sem pressa: se um dia a Erethea fizer IK de pé no
    jogo, esse arquivo diz em que quadros cada pé está apoiado. Para as
    animações que não vieram de vídeo, a Fornalha pode gravar o mesmo arquivo
    a partir dos apoios que a régua dela acha; é só pedir em "Pedidos para a
    Fornalha".
  - Licença: o GEM-X é NVIDIA Open Model License (uso comercial; créditos
    "GEM-X e SOMA-X - NVIDIA" e "Built with DINOv3"), aceita pela pessoa na
    janela da Fornalha. Os créditos entram no relatório do `export_credits`
    do projeto (`ai/creditos-e-licencas.md`); se a Erethea mostrar créditos
    do jogo, eles já vêm de lá.
- **PRs abertos**: nenhum. Regra para os próximos: merge um
  por vez, com o CI inteiro verde e conferindo conflito com o `main` antes;
  se conflitar, junte o `main`, valide o `doc/classes/ProjectSettings.xml` com
  `python3 -c "import xml.dom.minidom;xml.dom.minidom.parse('doc/classes/ProjectSettings.xml')"`
  e rode os testes.
- **Sessões Sonnet**: nenhuma rodando. As duas de 25/11 terminaram (cabelo
  no #40; terreno nos #38, #42 e #50).
- **Decisões de 25/11**: o path tracing da NVIDIA e, com ele, reflexos e GI
  por ray tracing ficam para depois do lançamento (item 3 e o fim do item 2 da
  Fase 4); os itens 7 (vegetação) e 8 (retarget) seguem com prioridade baixa
  (a Fornalha já faz a grama com vento e o retarget no Blender).
- **Falhas conhecidas do CI**, as duas intermitentes e sem relação com os PRs
  em que aparecem (refaça só o job que falhou, nunca faça merge com ele
  vermelho):
  - teste da janela no Windows: o editor sai com **0xC0000409** uns 10 s
    depois de abrir o `smoke_project`, sem evento do Windows nem dump; voltou
    duas vezes em 25/11 (#40 e #42). O #49 prende o ProcDump ao editor: na
    próxima falha, leia `procdump-editor.log` e o dump do artefato
    `erethea-window-test`;
  - instalador, passo "Update silently": **travou de novo em 25/11 (#45)**,
    então o experimento 2 (fechar o editor reaberto antes da parte gráfica)
    não resolveu; a suspeita passa ao instalador (o Restart Manager do
    `/CLOSEAPPLICATIONS`). Detalhes em "Falhas conhecidas do CI".
- **Lançamento (25/11)**: decidido pelo Kaiky: versão `v1.0.0`, sem
  assinatura por enquanto (o Azure Artifact Signing não aceita pessoa física
  no Brasil; a assinatura entra numa versão seguinte) e o nome já conferido no
  INPI. **A sessão na nuvem não consegue enviar tags** (o proxy do git recusa
  com HTTP 403; só branches passam), então o release sai pelo workflow
  `🔥 Erethea Release` rodado à mão no `main` com a versão e *publish*
  marcado (#52; `erethea/README.md`, "Lançar uma versão"; ferramenta
  `actions_run_trigger`, método `run_workflow`, `ref` `main`). Ele cria a tag
  no commit compilado e publica o release.
- **Próximos passos**:
  1. As partes 1 a 3 do teste noturno de 28/11 estão feitas e lançadas
     (bloco acima). O que vier do próximo teste do Kaiky ou da Fornalha entra
     num PR novo.
  2. O 0xC0000409 do teste da janela, só se o ProcDump pegar um dump
     (artefato `erethea-window-test`). O experimento 3 do instalador já foi
     descartado na investigação de 26/11 ("Falhas conhecidas do CI"). Em
     27/11 as rodadas do `main` e dos PRs desde 26/11 estavam todas verdes na
     primeira tentativa.
  3. A assinatura do instalador, quando o Kaiky tiver a conta (SignPath
     Foundation ou Certum; "Assinatura do instalador" no `erethea/README.md`).
  4. **Reflexos (ordem do Kaiky em 28/11, depois da `4.8.0-beta.1`)**: o PC
     dele tem só a RX 580, sem ray tracing, então os reflexos têm que
     funcionar bem nela, com o ray tracing por hardware como extra nas placas
     que têm; ele não testa versões intermediárias. Feito o primeiro passo
     (PR dos reflexos sem ray tracing): `rendering/erethea/reflections/mode`
     liga o SSR e o SDFGI da Godot nas cenas do jogo (`Automatic` em placa
     dedicada), teste `erethea/tests/raytracing/reflections_scene` no CI.
     E o segundo: `EretheaRayTracedReflections`, ray query no lugar do
     traçado do SSR (acerto exato, cor da tela quando o ponto está nela; fora
     dela fica o ambiente), `rendering/erethea/ray_tracing/reflections`
     `Automatic` no `Cinematic` com ray tracing; a estrutura de aceleração
     saiu das sombras para `erethea_ray_tracing_scene.cpp`, compartilhada.
     Próximo possível: sombrear os acertos fora da tela com a luz das
     cascatas do SDFGI. Antes eram:
     **Só depois do teste do Kaiky** (decidido por ele em 27/11): reflexos
     por ray tracing (Fase 4, item 2) e o pedido nº 6 da Fornalha, o visual
     anime nativo (contorno por pós-processo, com profundidade e normal e
     grossura em pixels, e luz em faixas como opção de material ou ambiente;
     desligado por padrão; ao terminar, dizer à Fornalha o nome da opção para
     ela ligar quando a bíblia pedir `guia_visual.render = "anime"`). Ele quer
     acompanhar os reflexos no PC dele. Depois: GI por ray tracing, o path
     tracing da NVIDIA e a Godot 4.8 estável (item 10 de "O que fazer
     agora"). Conferido em 27/11: a 4.8 estável ainda não saiu (só a
     `4.8-beta5` no `godotengine/godot-builds`), e o branch `nvidia-pt-dlss`
     da NVIDIA continua nos três commits de 02/11 sobre a Godot de junho
     (`c3e6b2c0`), então o path tracing segue esperando.
- **Lições**: compile sempre com `dev_mode=yes` (sem ele, avisos que o CI
  trata como erro passam, e trocar refaz o build inteiro, 23 min). Arquivos só
  do Windows também compilam aqui com o MinGW. Para provar que um teste pega a
  falha sem deixar função sem uso, mude a condição (por exemplo
  `if (!x || true)`) em vez de apagar a chamada. Ao resolver conflito no
  `ProjectSettings.xml`, o `</member>` fica fora do trecho em conflito: valide
  o XML sempre. Não encadeie `git push` depois do `prek` com `;`. Não faça
  merge de PR que mexe em `.github/workflows/` enquanto o `🔥 Erethea Release`
  roda: a tag é criada no commit compilado e, se os workflows dele já
  diferem dos do `main`, o token do workflow não pode criá-la (HTTP 403
  "Resource not accessible by integration" no passo "Publish the release";
  aconteceu com a primeira tentativa da `4.8.0-beta.2`, 29/11).

## O que é a Erethea

- Fork da Godot com nome próprio, janela moderna no Windows, visual melhor e
  ponte com a Fornalha (a "Fábrica de jogos" do Plano 1). Licença MIT.
- Repositório: `kaikyolf29-hub/-Erethea-Engine` (o nome começa com hífen).
  `main` é a engine; `upstream` espelha a Godot (nunca faça commit nele).
- Base: Godot 4.8-beta4, commit `b070e63b161aa816afac71dcfc9d60859d38f220`
  (17/11/2026). Quando a 4.8 estável sair, junte como em `erethea/README.md`,
  "Atualizar a Godot".
- Versão da Erethea: numeração própria, `0.x` até todas as fases ficarem
  prontas. Releases saem por tag `v<versão>` (`erethea/README.md`, "Lançar uma
  versão").
- O Kaiky escreve em português do Brasil. Código, comentários e commits em
  inglês no estilo da Godot; PRs e documentação da Erethea em português.

## Decisões já tomadas (não pergunte de novo)

| Tema | Decisão |
| --- | --- |
| Modo de trabalho | Autônomo, fase por fase. O Kaiky autorizou (20/11) o merge no `main` por você quando o CI passa. Ele só testa o instalador final. |
| Sistema | Windows primeiro (janela, instalador, testes); Linux tem que continuar compilando. |
| Placas | Não diga que algo funciona numa placa sem prova nela. Referência: RX 580 8 GB (sem ray tracing) e RTX 4060 Ti ou 5060 Ti 16 GB. O CI não tem placa: o que depender de placa fica "não testado na placa" até o teste final do Kaiky. |
| Compatibilidade | Projetos da Godot abrem como estão. Recurso novo que muda comportamento entra desligado, ou só vale em projetos da Fornalha (com `game.project.json`). |
| Visual do editor | O Kaiky quer o editor quase igual ao da Godot: melhorar, sem mudar o jeito de usar. |
| Marca | Só por `erethea/tools/rebrand.py` (confira com `--check`). Logo: o mascote em pixel art do Kaiky (bichinho vermelho de braços para cima) com uma coroa dourada que é só da Erethea, desde 30/11, no lugar do selo medieval: ícone do app e de projetos novos, splash, "Sobre", gerenciador de projetos, instalador, README e página de download. Desde 02/12, o ícone de fora (executável, barra de tarefas, atalhos e instalador) é só o mascote com a coroa, com fundo transparente e sem o quadrado, como o da Godot; dentro do editor nada mudou. Desenhado por `erethea/tools/make_branding.py`; o print original está em `erethea/branding/source/mascot.png`. |
| Streaming de texturas | Ligado por padrão em projetos novos só para texturas 3D; 2D e interface ficam como na Godot. |
| DLSS | Pelo Streamline no Direct3D 12; quem desenvolve baixa as DLLs da NVIDIA (licença), o CI testa o caminho sem DLL. |
| Assinatura do instalador | Sai sem assinatura por enquanto. No lançamento o Kaiky paga a assinatura (Azure Artifact Signing, ~US$ 10/mês; a Microsoft pode não aceitar pessoa do Brasil, então conferir; alternativas: SignPath Foundation, grátis para código aberto, ou certificado open source da Certum). Os passos de assinatura já estão no workflow de release, desligados até existir a variável `ARTIFACT_SIGNING_ENDPOINT` (`erethea/README.md`, "Assinatura do instalador"). |
| Execuções longas | Builds completos e suítes longas rodam no GitHub Actions (o repositório é público, os minutos são grátis): suba o branch e leia os checks. |
| Painel de IA | Quatro provedores: Ignis (padrão), Claude pela API, servidor OpenAI e, decidido pelo Kaiky em 22/11, o **Claude Code instalado no PC** (usa a assinatura dele, sem chave de API). |
| Erethea completa a Fornalha | A Erethea não só roda o que a Fornalha 3D gera: usa as ferramentas da engine para deixar o resultado melhor (visual, som, animação). Os pedidos da Fornalha para a Erethea entram nas fases abaixo. |
| Som | Bloco de som decidido em 22/11 (passo 3b): WAV da dublagem sem travar, eco por área, música que muda com o jogo e boca mexendo com a fala. |
| Teste conjunto | O CI da Fornalha testa com a Godot 4.6.1 enquanto a Erethea não fica pronta. No fim, o Kaiky instala a Erethea e a Fornalha 3D (versões de desktop) e pede as gerações por um prompt no PC dele; a qualidade da Fornalha é provada já ligada à Erethea. |
| Em aberto | Juntar a Fornalha dentro da Erethea no futuro ou manter dois apps ligados (a LibGodot deixa os dois caminhos abertos). Não precisa decidir agora. |
| Não duplicar a Fornalha (23/11) | Antes de cada recurso, confira no repositório da Fornalha (`kaikyolf29-hub/fornalha`, só leitura) se ela já faz. Ela já faz no script do jogo: a boca mexendo com a fala, piscar e olhar (`movimento.gd`), cabelo em cards com brilho anisotrópico (`cabelo.gdshader`), grama com MultiMesh e vento (`principal.gd`). A Erethea soma o que é de engine: renderização, desempenho, ferramentas. Por isso o item "boca com a fala" do som saiu do plano. |
| Trabalho em paralelo (23/11) | O Kaiky pediu para usar sessões mais baratas (Sonnet) em paralelo, com a sessão principal (Opus) coordenando e revisando. No máximo duas sessões Sonnet ao mesmo tempo além da principal: mais que isso esgota o limite de 5 horas da conta dele. Veja "Como trabalhar com sessões em paralelo". |
| Ordem do fim (22/11) | Lançamento (instalador final e o teste do Kaiky no PC, com a Fornalha 3D) **antes** de juntar a Godot 4.8 estável, que é o último passo. |

## Onde cada fase está

As fases e o "pronto quando" de cada uma vêm do Plano 2.

| Fase | Pronto quando | Estado |
| --- | --- | --- |
| 0 · Fork e marca | O instalador com o nome novo abre um projeto da Godot sem erro | Pronta (PR #3) |
| 1 · Janela nativa | O editor não tem mais a barra do sistema e encaixa nas bordas do Windows 11 | Pronta (PR #4 barra de título, PR #5 atualização automática; extras: janela moderna nos jogos #26 e canal de testes da atualização #27). A assinatura fica para uma versão depois da 1.0.0 |
| 2 · Visual rápido | A cena de referência fica visivelmente melhor que na Godot padrão, no mesmo FPS | Pronta (PRs #6 a #14: cena de referência, presets, pós-processamento, AMD FSR 3.1/4, XeSS, DLSS, streaming de texturas) |
| 3 · Ponte com a Fábrica | Um personagem vindo do Plano 1 aparece na cena sozinho e anda | Pronta (25/11): MCP (#15), validações (#16), logo (#17), importador do `game.project.json` (#18), elo ao vivo (#19), modo de teste (#20), painel de IA (#22, #24), bloco de som (#25, #29; a boca é da Fornalha) e prévia com LibGodot (#31). A prova com a Fornalha de verdade é do teste final |
| 4 · Visual avançado | A cena roda com ray tracing numa placa RTX e sem ele numa placa sem suporte | Pronta no CI (25/11): com ray tracing no lavapipe (sombras do sol e dos personagens com esqueleto, #34 e #35) e sem ele no WARP, igual à sem a opção (#48). No `main` também: raios de luz (#32), escolha por placa (#36), sombra de contato (#37, #45), terreno (#38, #42, #50), pele (#39), cabelo fio a fio (#40), materiais do glTF (#44) e cascatas (#46). Depois do lançamento: path tracing da NVIDIA, reflexos e GI por ray tracing. A prova na RTX e na RX 580 é do teste final |
| 5 · Geometria densa | Um modelo de milhões de polígonos roda sem LOD feito à mão | Pronta na primeira versão (#41, 25/11): divisão em pedaços na importação, com LOD e corte por pedaço (2 milhões de triângulos, 24× menos primitivas de perto). Seleção na placa, LOD contínuo e streaming do disco só se o teste final pedir; falta a prova na placa |

## O que fazer agora (na ordem)

### 1 a 3. Elo ao vivo, modo de teste e painel de IA: feitos

PRs #19, #20 e #22 no `main`. O painel de IA está em `modules/erethea_assistant/`
e em `erethea/README.md`, "Painel de IA". O teste com o Ignis de verdade e com a
API do Claude de verdade fica para o teste final do Kaiky.

Depois do #22, o PR #23 fez o teste do instalador parar em 4 minutos no passo
"Update silently" (que travou duas vezes até o limite do job) e guardar o log do
instalador (veja "Falhas conhecidas do CI"), e trouxe este plano.

### 3a. Quarta opção do painel: Claude Code com a assinatura (PR #24, feito)

Decidido pelo Kaiky em 22/11 e no `main` pelo PR #24. O
provedor "Claude Code (your subscription)" chama o Claude Code instalado no PC,
que usa a assinatura do Claude, sem chave de API e sem Node.

- Como roda (conferido na documentação oficial e no pacote do Claude Agent
  SDK): um processo por conversa, `claude -p --input-format stream-json
  --output-format stream-json --verbose`, mensagens `{"type":"user","message":
  {"role":"user","content":...},"parent_tool_use_id":null}` na entrada e as
  linhas `system/init`, `assistant` e `result` na saída. Só o servidor MCP do
  editor (`--mcp-config` com um arquivo no cache do editor,
  `--strict-mcp-config`), sem as ferramentas próprias (`--tools=`), com as do
  editor liberadas (`--allowedTools mcp__erethea`) e o resto recusado
  (`--permission-mode dontAsk`), `--max-turns 30`. Se o processo fechar, a
  próxima pergunta abre outro com `--resume <session_id>`. Não use `--bare`
  (ele ignora o login da assinatura). A `ANTHROPIC_API_KEY` é tirada do
  ambiente só na hora de abrir o processo.
- Canos com espera (`execute_with_pipe(..., true)`): no Windows, um cano sem
  espera pode aceitar só parte de uma mensagem. A leitura só pega o que já
  chegou (`get_length()`), então não trava o editor. A Erethea não escapa aspas
  dentro de argumentos no Windows: por isso a pergunta vai pela entrada, o
  `--mcp-config` é um arquivo e o prompt de sistema vai sem aspas duplas.
- O servidor MCP liga sozinho (`EretheaMcpPlugin::ensure_server`) e o painel
  acompanha as ferramentas que chegam por ele
  (`set_server_call_observer`), para o desfazer funcionar.
- Teste: `erethea/tests/assistant/fake_claude.py` faz o papel do Claude Code
  (mesmo formato, age pelo MCP); o `test_assistant.py` confere linha de
  comando, chave fora do ambiente, segunda pergunta no mesmo processo, volta na
  mesma sessão e desfazer.
- O teste com o Claude Code de verdade fica para o teste final do Kaiky.

### 3b. Bloco de som (decidido em 22/11)

A Fornalha gera efeitos (`Audio/efeitos/<evento>_<n>.wav`), música por situação
(`Audio/musica/<situacao>.wav`: exploracao, vila, floresta, combate, chefe,
masmorra) e dublagem (`Audio/dublagem/<id>_<nn>.wav` com
`<id>_<nn>.boca.json`: `{"quadros_por_segundo": 30, "abertura": [...]}`). Um PR
por item, só em projetos da Fornalha ou desligado por padrão:

1. **WAV da dublagem sem travar** (PR #25): o leitor de WAV da Godot
   (`scene/resources/audio/audio_stream_wav.cpp`, trechos `// Erethea:`)
   aceita o cabeçalho de stream do Ignis (tamanhos do RIFF e do `data` em 0
   ou 0xFFFFFFFF: o som vai até o fim do arquivo) e calcula o próximo bloco em
   64 bits (em 32 bits, um tamanho perto de 0xFFFFFFFF voltava ao mesmo bloco e
   lia o som como cabeçalho, com milhares de erros). Teste em
   `tests/erethea/test_erethea_wav_stream.cpp`. Correção genérica: falta
   propor à Godot (issue e PR no `godotengine/godot`, quando o Kaiky quiser
   abrir com a conta dele).
2. **Eco por área** (PR #25): o `build_fornalha_scenes` dá a cada área um
   `Area3D` "Eco" que manda os sons para um barramento com reverberação pelo
   tipo (seis acústicas: caverna, salao, ruinas, vila, floresta, montanha) ou
   pelo campo opcional `acustica`; os barramentos que faltam entram no
   `default_bus_layout.tres`. Desliga em `editor/erethea_fornalha/area_acoustics`.
   Veja `erethea/README.md`, "Som".
3. **Música que muda com o jogo** (PR #29, feito): o `AudioStreamWAV` ganhou
   `bpm`, `beat_count` e `bar_beats` (como o Ogg; correção genérica a propor à
   Godot, teste em `tests/erethea/test_erethea_wav_bpm.cpp`), e o
   `build_fornalha_scenes` acerta
   o `.import` de cada `Audio/musica/<situacao>.wav` (laço, bpm, compassos × 4)
   e põe na `principal.tscn` o nó `Musica` do grupo `erethea_musica`
   (`AudioStreamInteractive`, troca no fim do compasso) que o `Sons` da
   Fornalha chama. Desliga em `editor/erethea_fornalha/interactive_music`.
   Falta ouvir de verdade (o CI não toca som). Veja `erethea/README.md`, "Som".
4. **Boca mexendo com a fala**: já feito pela Fornalha, sem nada a fazer na
   Erethea (decidido em 23/11). O `Sons.falar()` dela toca a fala presa ao
   personagem e passa a curva do `.boca.json` ao `Rosto` do `movimento.gd`, que
   gira o osso `jaw` (e ainda pisca e mexe os olhos). A Erethea soma o eco da
   área à fala (item 2). Se um dia a Fornalha mandar modelos com forma de boca
   (blend shape) em vez de osso, aí sim cabe um complemento aqui.

Com isso o bloco de som está fechado. A Fornalha atendeu os pedidos 1 a 4
(`.musica.json`, grupo `erethea_musica`, `Sons.falar` com `personagem` e
`texto` no `.boca.json`, osso da boca no `forja.json`).

### 4. Prévia com LibGodot (último item da Fase 3, PR #31)

**Estado (25/11): PR #31 aberto**, revisado; a saída 0xE0464645 no Windows foi
corrigida, falta o CI verde (veja "Estado em 25/11"). O que ele traz: `modules/erethea_preview/` (`EretheaPreview` e
`EretheaPreviewLoop`), `--erethea-preview=<glb>` com captura, troca de asset
por arquivo de controle, `erethea/tests/preview/` e `erethea/tests/libgodot/`
(programa C que carrega a biblioteca), workflow `erethea_preview.yml` (os jobs
que compilam a biblioteca só rodam quando os arquivos ligados a ela mudam), e
o pedido nº 9 para a Fornalha. O plano original segue para referência:

Plano 2: "A LibGodot, que chegou na 4.6, permite embutir a engine em outro
programa. A Fornalha pode mostrar o asset já com o renderizador da engine, do
jeito que vai ficar no jogo."

Feito neste PR (documentado em `erethea/README.md`, "Prévia para a Fornalha"):

1. **LibGodot na base 4.8**: `scons ... library_type=shared_library` gera a
   biblioteca (`bin/liberethea.linuxbsd.editor.x86_64.so`, `.dll` no Windows).
   A API C é `core/extension/libgodot.h` (`libgodot_create_godot_instance` e
   `libgodot_destroy_godot_instance`) e a instância é um `GodotInstance` com
   `start()` e `iteration()`, chamados pela API GDExtension. Nada foi mudado.
2. **`modules/erethea_preview/`**: `EretheaPreview` (cena: `.glb`/`.gltf` lido
   em tempo de execução, câmera enquadrada pelo AABB que gira, chão, sol com
   sombra, céu procedural) e `EretheaPreviewLoop` (laço principal sem
   projeto). Entra por `--erethea-preview=<arquivo>`; a única mudança em
   arquivo da Godot é `main/main.cpp` (marcada `// Erethea:`). Opções:
   `--erethea-preview-capture=`, `-frames=`, `-control=` (troca de asset sem
   reiniciar), `-quality=`. Sem os argumentos, nada muda.
3. **Testes**: `erethea/tests/preview/test_preview.py` (Linux e Windows) e
   `erethea/tests/libgodot/` (programa C + teste), no `erethea_preview.yml`.
4. **Pedido para a Fornalha** nº 9 (abaixo).

Limites: uma instância por processo; sem placa de vídeo no CI (lavapipe e
ANGLE/WARP); a biblioteca e o executável da prévia ainda não entram no
instalador nem no release (só artefatos do CI): falta decidir com o Kaiky
se o instalador leva a DLL. Fora do escopo: desenhar dentro de um widget da
Fornalha (a LibGodot abre a própria janela).

### 5. Fechar a Fase 3

- Confira o "pronto quando": num projeto da Fornalha recém-gerado, abrir na
  Erethea monta as cenas sozinho e o personagem anda (o teste
  `erethea/tests/fornalha_link/test_fornalha_link.py` e o `run_test` provam
  isso no CI; a prova com a Fornalha de verdade fica para o teste final).
- Os pedidos para a Fornalha (abaixo) foram mandados ao Kaiky em 22/11. Mande
  de novo só o que mudar.

### 6. Extras pendentes das Fases 1 e 2 (pequenos, opcionais)

- ~~Janela moderna também nos jogos~~ (pronto no PR da tarefa): configuração
  de projeto `display/window/erethea/modern_title_bar`, desligada por padrão;
  o jogo que a liga desenha a própria barra. Documentada em `erethea/README.md`
  ("Janela moderna e barra de título") e testada no `erethea_window.yml`.
- ~~Canal de testes da atualização~~ (PR #27): configuração do editor
  `erethea/update/prereleases`, desligada por padrão.
- Geração de quadros (FSR 3.1 e DLSS): o plano cita "upscaling e geração de
  quadros"; hoje só há upscaling.
- DLSS no Vulkan (hoje só Direct3D 12). Atenção: o Streamline da NVIDIA, no
  Vulkan, precisa interceptar a criação da instância e do dispositivo Vulkan
  (o `sl.interposer` no lugar do carregador, ou `slSetVulkanInfo` com as
  extensões e recursos que ele pede), o que mexe no driver Vulkan da Godot
  (`drivers/vulkan/`). Não é tarefa para sessão barata e não dá para provar sem
  placa NVIDIA: faça com cuidado, desligado por padrão, e deixe a prova para o
  teste final.
- ~~Compressão automática na importação dos assets da Fornalha~~ (PR das
  texturas dos modelos, 25/11): não ligava. A Godot só comprime (e a Erethea
  só faz streaming) quando o editor desenha a textura num material 3D, o que
  nunca acontece na importação sem tela da Fornalha. A montagem das cenas
  agora marca as texturas dos modelos como usadas em 3D
  (`ResourceImporterTexture::erethea_mark_used_in_3d`, `// Erethea:`), e o
  teste da Fornalha prova com uma textura no herói.

### 7. Fase 4 · Visual avançado

Pronto quando: a cena de referência roda com ray tracing numa placa RTX e sem
ele numa placa sem suporte. Um PR por item, cada um desligado por padrão e
comparado na cena de referência:

1. **Escolha por placa** ("melhor resultado em cada placa"): no primeiro uso,
   medir a placa (fabricante, VRAM, suporte a ray tracing pelo
   `RenderingDevice`) e escolher o caminho de iluminação e o upscaler: path
   tracing da NVIDIA numa RTX forte, ray tracing da Godot em AMD/Intel com
   suporte, SDFGI e lightmaps sem ray tracing (RX 580). O dev pode travar a
   escolha no projeto; o jogo exportado faz a mesma escolha no PC de quem joga.
   Estenda o preset "Automatic" de `modules/erethea_quality/`.

   **Feito (PR da escolha por placa, 25/11)**, sem mexer no núcleo:
   - `rendering/erethea/temporal_upscaler` ganhou `Automatic` (valor 4):
     DLSS na NVIDIA e XeSS na Intel quando podem rodar, AMD FSR nas outras e
     quando aqueles não podem, FSR 2.2 onde nenhum roda. A cada quadro usa o
     primeiro que consegue e solta os outros
     (`EretheaUpscaler::get_automatic_order`, testado por fabricante).
   - `rendering/erethea/ray_tracing/sun_shadows` (`Disabled`, `Automatic` =
     padrão, `Enabled`): põe o `EretheaRayTracedShadows` no `Compositor` de
     cada `WorldEnvironment` (criado se não houver) e das câmeras com
     compositor próprio, só no jogo rodando. `Automatic` só liga quando o
     preset de qualidade é `Automatic` e escolhe `Cinematic` (placa dedicada
     com ray tracing); projetos da Godot (preset `Disabled`) não mudam.
     Teste: `erethea/tests/raytracing/auto_project` no CI (lavapipe); provado
     que falha com a configuração desligada.
   - Projetos novos da Erethea começam com o upscaler `Automatic` (além do
     preset `Automatic` que já tinham).
   - Falta: o path tracing da NVIDIA (item 3) entra na linha das RTX quando
     existir; a prova na RX 580 e na RTX é do teste final. VRAM não entrou
     na escolha (o preset já separa integrada de dedicada); se o teste final
     mostrar placa dedicada fraca sofrendo no Cinematic, use
     `RenderingDevice::get_memory_usage`/limites do driver para descer um nível.
2. **Ray tracing da Godot**: a 4.7 trouxe a base de ray tracing no
   `RenderingDevice` (só a "tubulação"). Montar as estruturas de aceleração da
   cena e fazer, nesta ordem, sombras suaves, reflexos e iluminação global por
   ray tracing, como opção em `servers/rendering/renderer_rd/` ou num módulo.
   Confira se o lavapipe do runner Linux e o WARP do Windows (DXR) têm ray
   tracing; se tiverem, o CI prova a imagem; se não, prova só o caminho sem
   ray tracing.

   **Estado (23/11): sombras do sol num PR aberto** (branch
   `claude/happy-dijkstra-gueto9`). Testado no lavapipe do contêiner: numa
   cena simples (`erethea/tests/raytracing/shadows_scene`) as sombras caem no
   lugar certo, presas ao que encosta no chão e suaves longe dele; na cena de
   referência, com `--rt=shadows`, ficam no mesmo lugar das do mapa de sombra
   (RMSE 2,5 a 3,5 de dia, só as bordas mudam). O que já está provado e
   decidido:
   - A base 4.8 tem a tubulação (experimental, Vulkan): `blas_create`/
     `blas_build`, `tlas_create`/`tlas_build`, pipelines de ray tracing,
     `hit_sbt_*`, `raytracing_list_*` e os recursos `SUPPORTS_RAY_QUERY` e
     `SUPPORTS_RAYTRACING_PIPELINE`. O D3D12 com ray tracing ainda é um PR
     aberto na Godot (#118654). A Godot não tem nenhum recurso de
     renderização que use isso (nem sombras, nem reflexos, nem GI): a Erethea
     é a primeira.
   - O lavapipe do Ubuntu 24.04 (Mesa 25.2, o mesmo do CI) tem ray query e
     pipeline de ray tracing. No contêiner do Claude Code dá para testar:
     `sudo apt-get install -y mesa-vulkan-drivers vulkan-tools` e rodar com
     `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a -s
     "-screen 0 1280x720x24" bin/erethea... --path <projeto> --audio-driver
     Dummy`. Um teste em GDScript (BLAS de um triângulo, TLAS, compute com
     `#extension GL_EXT_ray_query : require` compilado pela Godot) deu os
     acertos certos.
   - Pegadinha da API: o `tlas_build` recusa instância com `hit_sbt_range == 0`
     mesmo quando só se usa ray query (sem tabela de shaders). Use
     `1 << 32` (um grupo, a partir do 0). Vale propor à Godot aceitar 0.
   - Desenho: um `CompositorEffect` (`EretheaRayTracedShadows`, módulo
     `modules/erethea_raytracing/`), como os efeitos de `erethea_post`: quem
     quer adiciona ao `Compositor`, então fica desligado por padrão e não custa
     nada a quem não usa. Ele roda em `PRE_OPAQUE` (depois da passada de
     profundidade do Forward+), lança, de cada pixel, raios até o primeiro sol
     (cone do tamanho do disco solar, `samples` raios) e grava a máscara
     `erethea_rt`/`shadow_mask` (R8) nos buffers de renderização.
   - Mudanças no núcleo (pequenas, todas com `// Erethea:`):
     `RendererSceneRender` ganhou o pedido do efeito
     (`erethea_request_ray_tracing(raio)`, válido no quadro e no seguinte) e a
     lista de geometria; o `RendererSceneCull::_render_scene` junta, só quando
     há pedido, a geometria num raio em volta da câmera (visível ou não, para
     o que está fora da tela ainda fazer sombra) e entrega antes do
     `render_scene`; o Forward+ liga a flag
     `SCENE_DATA_FLAGS_USE_ERETHEA_RT_SHADOWS` quando há pedido e a máscara
     existe, põe a máscara no binding 39 do conjunto 1 (branca quando não há)
     e aplica `min(sombra, máscara)` na primeira luz direcional, depois da
     opacidade da sombra (funciona com o mapa de sombra da luz desligado).
   - No módulo: BLAS por malha (posições lidas uma vez pelo
     `mesh_create_arrays_from_surface_data`, em float 32), TLAS por quadro com
     as malhas sem esqueleto e as instâncias das MultiMesh (transformações
     lidas do buffer uma vez por segundo, filtradas pelo raio), normal tirada
     da profundidade, viés pela distância. Superfície de costas para o sol
     (pela normal tirada da profundidade) fica com a máscara em 1 e a
     iluminação cuida: escurecer ali fazia degraus nas faces de objetos low
     poly (o problema do terminador).
   - **Depois deste PR**: personagens com esqueleto (BLAS atualizada pela
     pose) e partículas; reflexos e GI pelo mesmo caminho; a escolha por placa
     (item 1) passa a ligar o efeito em placas com ray query; a prova de
     velocidade na RTX fica para o teste final.
   - **Personagens com esqueleto: feito (PR das sombras dos personagens,
     25/11).** Como ficou, diferente do plano de 23/11 por um motivo: o
     `blas_create` registra a BLAS como dependente dos buffers de vértices, e o
     RD apaga os dependentes junto com o buffer; montar a BLAS direto do buffer
     da `MeshInstance` deixaria RIDs apagados no cache quando a malha mudasse.
     Então:
     - No núcleo, só uma função de leitura (`// Erethea:`):
       `MeshStorage::erethea_mesh_instance_get_surface_vertices(mesh_instance,
       superfície, &contagem, &passo, &última_mudança)`, que devolve o buffer
       onde o esqueleto e as blend shapes deixaram os vértices (posições em
       float 32 primeiro), ou `RID()` quando a superfície desenha os vértices
       da própria malha (superfície 2D ou comprimida também dá `RID()`).
     - No módulo: `DeformedBLAS` por mesh instance, com cópias próprias das
       posições (`buffer_copy` na placa) e os buffers de índices da BLAS da
       malha; refeita só nos quadros em que `last_change` muda (personagem
       parado não custa nada). A BLAS deformada é apagada antes dos buffers da
       malha (`free_mesh` cuida disso).
     - Teste: `--skinned-check` na `erethea/tests/raytracing/shadows_scene`
       (braço de dois ossos, reto e dobrado, dois pontos do chão medidos), no
       CI no passo "Check the ray traced shadows of a skinned mesh". Provado
       que falha com a sombra presa à pose de repouso. Pegadinha: o
       `MeshInstance3D.skeleton` vem vazio nesta base; aponte para o
       `Skeleton3D` (`NodePath("..")`).
     - Falta: partículas; reflexos e GI pelo mesmo caminho; a prova de
       velocidade na RTX fica para o teste final.
3. **Path tracing do fork RTX da NVIDIA** (MIT, lançado na GDC 2026): estudar e
   trazer como opção só para RTX, com a mesma configuração.

   **Estudo (25/11):** o fork é `NVIDIA-RTX/godot`, branch `nvidia-pt-dlss`
   (também `nvidia-pt-dlss-dev` e `backport/nvidia-pt-dlss-4.6.3`), sem
   binários. Sobre a Godot `master` de início de novembro (merge do PR
   #119319), quase a nossa base 4.8-beta4. São três commits de L. Sikkes
   (02/11): "Miscellaneous", "Dependencies" (o Streamline em
   `thirdparty/streamline/`, +13 mil linhas) e "Pathtracer + DLSS" (297
   arquivos, +36,6 mil linhas): o path tracer dentro do Forward+
   (`render_raytracing*.cpp`, `shaders/raytracing/`, pipeline de ray tracing
   do Vulkan, materiais, luzes, decalques e névoa no path tracer) e o **DLSS
   pelo Streamline no Vulkan** (`drivers/streamline/`), que é o extra "DLSS no
   Vulkan" da lista. Muda 218 arquivos da Godot (núcleo, drivers Vulkan,
   D3D12, Metal e GLES3, editor, cena); só 26 deles a Erethea também mudou (o
   gancho das sombras por ray tracing no Forward+ e no cull, o driver Vulkan,
   `main.cpp`, o CI). Decisão: trazer como tarefa própria, depois dos PRs da
   fila e antes do lançamento se der tempo, num branch só dele: juntar os três
   commits, resolver os 26 arquivos, conferir que com a configuração padrão a
   cena de referência continua igual à Godot (o CI prova), ligar só em RTX pela
   escolha por placa (item 1) e escolher entre o DLSS da NVIDIA (Vulkan) e o da
   Erethea (D3D12) sem duplicar o Streamline. Risco: 218 arquivos do núcleo a
   manter até a NVIDIA levar isso para a Godot (o que diminui quando ela
   levar). O lavapipe tem pipeline de ray tracing, então o CI consegue provar
   que o path tracer desenha.
   Tentado em 25/11 (`git cherry-pick` dos três commits sobre o `main`, depois
   de `git fetch --depth=5 https://github.com/NVIDIA-RTX/godot nvidia-pt-dlss`):
   o "Miscellaneous" é quase todo a infraestrutura de CI da NVIDIA (ações do
   GitHub copiadas em `.github/actions/changed-files/`, com 2 MB de
   JavaScript, workflows próprios) e o SDK Aftermath (`drivers/aftermath/`), e
   já conflita no CI (a base dela é um pouco mais antiga que a nossa nos
   arquivos `.github`). Na integração, deixe de fora o `.github` e o
   Aftermath, traga só o `thirdparty/streamline/` e o path tracer, e resolva
   os arquivos de renderização com os trechos `// Erethea:`.
   Segunda tentativa (25/11, já com o #36 no `main`): o "Miscellaneous" é só
   `.github`, `.gitignore` e pre-commit (fica de fora inteiro); o
   "Dependencies" entra limpo; o "Pathtracer + DLSS" dá **33 arquivos em
   conflito**, muitos que a Erethea nem tocou (`godot_shape_3d.h`,
   `visual_shader.cpp`, `light_3d.*`, `material.cpp`, `mesh_library.cpp`,
   `shader_preprocessor.*`, `particles_storage.cpp`, `texture_storage.*`...),
   porque a base da NVIDIA está noutro ponto do `master`. **Decisão (25/11):
   fica para depois do lançamento**, ou para quando a NVIDIA levar o path
   tracer para a Godot (aí ele chega na junção da Godot sem custo). No
   lançamento, as RTX usam o ray tracing da própria Erethea (sombras, item 2).
   Se for retomar: refaça o cherry-pick sobre a base da Godot que a NVIDIA usou
   (`c3e6b2c0`, merge do PR #119319) num branch à parte, e só depois junte
   esse branch no `main`, resolvendo apenas os conflitos com a Erethea.
4. **Sombras**: cascatas melhores e sombras suaves por ray tracing (do item 2).
   **Sombra de contato: feita (PR da sombra de contato, 25/11)**, pedido nº 2
   da Fornalha junto com a pele. `EretheaContactShadows` em
   `modules/erethea_raytracing/`: na tela, em qualquer placa com o Forward+
   (inclusive a RX 580), grava a mesma máscara `erethea_rt/shadow_mask` que o
   Forward+ aplica ao sol (`min` com o mapa de sombra). No núcleo, um pedido de
   máscara sem juntar geometria (`erethea_request_shadow_mask`, `// Erethea:`).
   Onde o ray tracing roda, ela não faz nada. Teste:
   `erethea/tests/raytracing/contact_scene` (no CI). Achados no caminho: no
   GLSL, `params.length` num bloco uniforme é lido como o método `.length()`
   (dê outro nome); e o efeito só pede a máscara depois de ter a pipeline,
   senão uma máscara nunca escrita escurece a cena inteira.
   **Ligada sozinha pela placa (PR seguinte, 25/11):**
   `rendering/erethea/contact_shadows/sun` (`Disabled`, `Automatic` = padrão,
   `Enabled`), como a `sun_shadows` do ray tracing: `Automatic` liga com o
   preset `Automatic` em placa dedicada (`Balanced` ou `Cinematic`; na RTX ela
   se cala onde o ray tracing roda), não na integrada. O código que põe um
   efeito nas cenas em execução virou `EretheaSceneEffects`
   (`erethea_scene_effects.*`), usado pelos dois. Achado: um sinal só aceita a
   mesma função uma vez, mesmo com outros argumentos no `bind`; por isso há uma
   conexão só ao `node_added`, que percorre a lista de efeitos (o teste
   `auto_project`, que agora confere os dois efeitos, pegou isso numa câmera
   criada depois). A prova de custo na RX 580 é do teste final.
   **Cascatas (PR do sol do mundo, 25/11):** no `World/mundo.tscn` que a
   Erethea monta para a Fornalha, o sol mistura as cascatas
   (`blend_splits`, sem a emenda visível) e alcança o mundo inteiro
   (`get_sun_shadow_distance`: o dobro da borda de área mais longe, de 100 a
   300 m). Ficou de fora o PCSS (`light_angular_distance`): custo alto na
   RX 580 sem prova; se o teste final pedir sombra mais suave sem ray tracing,
   ligue pelo preset `Cinematic` só.
5. **Pele: feito o que faltava (PR da pele, 25/11)**. A Godot já tem o perfil
   por canal (modo pele) e o mapa de espessura (transmitância com textura); a
   Erethea somou `rendering/erethea/subsurface_scattering/follow_surface`
   (0 = filtro da Godot): o filtro deixa de vazar luz entre peles em
   profundidades diferentes (Jimenez, "follow surface"; trechos `// Erethea:`
   no `subsurface_scattering.glsl`, `ss_effects.*` e `rendering_server.cpp`).
   Teste `erethea/tests/sss_scene` nos dois sentidos no CI. O pedido para a
   Fornalha (ligar no projeto e usar a transmitância) está no README, "Pele".
   **Materiais em camadas** (terra, sujeira, molhado), pele com subsuperfície
   melhor (perfil de espalhamento por canal, mapa de espessura e sombra de
   contato), cabelo (incluindo **fio a fio**: fitas viradas para a câmera ou
   curvas, alfa por hash e brilho anisotrópico, para a Fornalha mandar o
   penteado direto), tecido e olhos: recursos de material num módulo
   (`modules/erethea_materials/`), com exemplos na cena de referência. Pele e
   cabelo fio a fio são pedidos da Fornalha.
6. **Terreno nativo** com pintura de materiais, criado a partir do blockout do
   Plano 1 (`World/blockout.glb` e as áreas do `game.project.json`): malha por
   clipmap, colisão `HeightMapShape3D`, pintura no editor. O Terrain3D (MIT)
   serve de referência; a Fornalha pede compatibilidade com ele (32 materiais,
   detiling, triplanar). **Feito em três partes** (`modules/erethea_terrain/`,
   seção "Terreno" do README): parte 1 (PR #38) o nó `EretheaTerrain3D` e o
   recurso `EretheaTerrainData`; parte 2 (PR #42) pintura no editor e emendas do
   clipmap; **parte 3** o chão do blockout vira terreno
   (`editor/erethea_fornalha/terrain_from_blockout`, desligado por padrão, em
   `modules/erethea_fornalha/erethea_fornalha_terrain.*`): amostra as alturas do
   `chao-col` numa grade de 1 m, salva `World/terreno.res` e
   `World/terreno_materiais.res` (quatro camadas de cor lisa tiradas da cor do
   chão), pinta o mapa de controle por inclinação e tipo de área (vila: terra,
   arena: areia, masmorra/caverna/salão/ruínas/montanha: pedra), põe o nó
   `Terreno` no `mundo.tscn` e esconde o chão do blockout, sem colisão; um
   terreno mudado à mão fica. Teste no `test_fornalha_import.py` (o herói anda
   no terreno; falha sem o código) e testes de unidade. **Não provado**: o chão
   de verdade da Fornalha numa placa (RX 580, RTX), a pintura com o mouse no
   editor, e a cor por vértice do chão (manchas de terra e grama seca), que o
   terreno não leva. Falta, se o Kaiky quiser: texturas de foto no lugar da cor
   lisa, atualização parcial da colisão ao pintar e o anel do pincel.
7. **Vegetação**: espalhador com LOD, impostores e vento (MultiMesh,
   `visibility_range`, sombreador de vento).
8. **Animação**: retarget automático para o esqueleto padrão do Plano 1 (a
   Fornalha passou a usar o esqueleto de jogo do MakeHuman com nomes da Unreal;
   confira no repositório dela) e locomoção com o MotionBricks da NVIDIA
   (conferir a licença antes).
9. **Efeitos de compositor** prontos: névoa de altura e raios de luz (pedido da
   Fornalha). **Raios de luz: feito no PR #32** (`EretheaLightShafts` em
   `modules/erethea_post/`, `--post=shafts` e `--sun=front` na cena de
   referência, passo próprio no CI). **Névoa de altura: não precisa de código**,
   é a do `Environment` da Godot (`fog_enabled` + `fog_height_density`),
   documentada no README. Falta a prova de velocidade na RX 580 (lista do teste
   final).
10. Teste de pronto no CI com o que der (WARP/lavapipe); a prova na RTX e na
    RX 580 entra na lista do teste final do Kaiky.
    **Feito (25/11, PR do teste sem ray tracing):** com ray tracing, o passo
    "Capture the ray traced shadows" no lavapipe (desde o #34); sem ray tracing,
    o workflow `erethea_raytracing_fallback.yml` no WARP do Direct3D 12 (que não
    tem ray tracing nesta base): a cena de referência com `--rt=shadows` avisa
    e sai igual à sem a opção (RMSE ≤ 0,5), e o `EretheaRayTracedShadows`
    colocado à força numa cena só avisa.

### 8. Fase 5 · Geometria densa

Pronto quando: um modelo de milhões de polígonos roda sem LOD feito à mão.

1. Na importação, quebrar a malha em meshlets e montar a hierarquia de
   simplificação (o `meshoptimizer` já está em `thirdparty/`, com
   `meshopt_buildMeshlets` e `meshopt_simplify`).
2. Seleção e corte por cluster na placa (compute shader e desenho indireto; o
   `RenderingDevice` da Godot não tem mesh shaders, conferir na base actual).
3. Streaming das páginas de clusters do disco conforme a câmera.
4. Opção por malha (desligada por padrão), comparação na cena de referência
   e um teste com um modelo de milhões de polígonos medindo FPS e memória.
   É também o pedido da Fornalha de "geometria virtual" para cenário denso
   (castelos, vilas).

**Estado (25/11): primeira versão feita (PR da geometria densa)**, que já
cumpre o "pronto quando". `modules/erethea_dense_geometry/` (só no editor): na
importação, com `rendering/erethea/dense_geometry/cluster_triangles` (padrão 0)
ou a opção de importação de mesmo nome, um `EditorScenePostImportPlugin`
(`pre_process`, antes de a Godot gerar os LODs) divide as malhas grandes em
pedaços espaciais (mediana dos centros no eixo mais longo) e cada pedaço vira
um `ImporterMeshInstance3D` filho. A Godot gera os LODs de cada pedaço com as
bordas presas (`SIMPLIFY_LOCK_BORDER`, sem rachar), corta cada um sozinho e
escolhe o LOD de cada um pela distância dele. Nada no núcleo. Teste de 2
milhões de triângulos no CI (`erethea_dense_geometry.yml`): de perto, 43.008
primitivas em vez de 1.048.576 e quadro de ~190 ms para ~37 ms no lavapipe.
Limites: os pedaços usam as configurações de importação padrão (as por malha
do diálogo avançado ficam com o nome da malha original); de longe a divisão
desenha um pouco mais (o LOD mais simples de cada pedaço). Próximos passos,
se o teste final pedir: seleção na placa (compute e desenho indireto),
hierarquia contínua de LOD e streaming do disco (itens 1 a 3 acima).

### 9. Lançamento

1. O Kaiky confere o nome no INPI e o domínio (só ele pode).
2. Assinatura do instalador (o Kaiky paga e cria a conta; você liga a variável
   e confere o workflow).
3. `erethea/TESTE_DO_CRIADOR.md`: lista curta do que o Kaiky testa no PC dele
   (instalador, abrir projeto da Godot, barra de título, presets, upscalers na
   RTX, ray tracing na RTX e sem ele na RX 580, Fornalha ligada, painel de IA
   com o Ignis, com a API e com o Claude Code, modelo pesado). Inclui o
   **teste conjunto**: o Kaiky instala a Erethea e a Fornalha 3D de desktop,
   pede por um prompt um jogo (personagem, movimento, cenário, efeitos,
   música, dublagem), e a Erethea abre, monta as cenas e roda o jogo; ele
   procura falhas e o que melhorar.
4. Tag `v1.0.0` (ou a versão que o Kaiky quiser) e o release com o
   instalador: da nuvem, pelo workflow `🔥 Erethea Release` rodado à mão no
   `main` com *publish* marcado. Só então avise o Kaiky para baixar e testar.

Feito em 25/11: os itens 1, 3 e 4 (release `v1.0.0`). O item 2 fica para uma
versão seguinte, sem assinatura por enquanto.

### 10. Godot 4.8 estável (depois do lançamento)

Decidido pelo Kaiky em 22/11: vem depois do lançamento. Quando a Godot
lançar a 4.8 estável, junte no `upstream` e no `main` como em
`erethea/README.md` ("Atualizar a Godot"), rode `rebrand.py --check`, troque o
`GODOT_BASE_VERSION` do workflow da cena de referência e deixe o CI inteiro
passar.

## Pedidos para a Fornalha (o Kaiky cola no chat da Fornalha)

Mandados ao Kaiky em 22/11 (os itens 1 a 5 são do bloco de som).

```text
Pedidos da Erethea Engine para a Fornalha 3D (complemento; se preferir outro formato, a Erethea se adapta).

SOM: a Erethea vai cuidar do eco de cada área, da música que muda com o jogo e da boca mexendo com a fala. Para isso, precisa destes dados:

1. Música: junto de cada Audio/musica/<situacao>.wav, gravar Audio/musica/<situacao>.musica.json com {"situacao", "bpm", "compassos", "tonica", "loop": true}. Com isso a Erethea marca o laço certo e troca de música no fim do compasso.

2. Troca de música num lugar só: o jogo pede a música pela situação (Sons.tocar_musica("combate")), não pelo caminho do arquivo. Quando existirem nós no grupo "erethea_musica", o Sons só chama get_tree().call_group("erethea_musica", "tocar", situacao) e deixa a Erethea fazer a transição. Sem esse grupo (na Godot comum), toca como hoje.

3. Fala: no <id>_<nn>.boca.json, acrescentar "personagem": "<id de quem fala>" e "texto": "<a frase>". No jogo, uma função Sons.falar(personagem, arquivo) que toca a fala presa ao personagem (AudioStreamPlayer3D filho dele). Hoje a dublagem é gerada, mas o jogo não toca.

4. Boca no modelo: cada personagem precisa de um osso da mandíbula ou de uma forma (blend shape) de boca aberta, sempre com o mesmo nome, e esse nome no <id>.forja.json, por exemplo "boca": {"osso": "jaw"} ou "boca": {"forma": "jawOpen"}. A Erethea usa a curva da boca para mexer nele.

5. Áreas: nada a mudar. A Erethea escolhe o eco pelo tipo de cada área do game.project.json (caverna, floresta, castelo, vila...). Se quiser escolher à mão, um campo opcional "acustica" na área.

Sobre o WAV da dublagem: a Fornalha já conserta o cabeçalho que vem do Ignis. A Erethea também vai aceitar o WAV do Ignis direto, então o conserto pode ficar, não atrapalha.

JÁ PEDIDOS ANTES (continuam valendo):

6. Elo ao vivo: um WebSocket em /fornalha/ponte/ws na API local (porta 11480) e o campo "websocket": "/fornalha/ponte/ws" na resposta do GET /fornalha/ponte. A Erethea manda {"tipo":"ola","programa","versao","projeto","monta_cenas":true} e {"tipo":"cenas", ...relatório}; a Fornalha empurra {"tipo":"ponte","versao","arquivos"} quando grava algo. Quando a Erethea disser monta_cenas, a Fornalha não precisa rodar o montar.gd. Até lá a Erethea funciona pelo GET de hoje.

7. Teste: chamar a Erethea com --agent-test=<pasta> (e --agent-test-seconds=<s>, --agent-test-inputs=<arquivo.json>) e ler <pasta>/report.json; sai com 0 quando passa, 1 quando falha, 2 quando as opções estão erradas. O teste_automatico da Fornalha continua funcionando.

8. Depois (quando a Erethea tiver a prévia com LibGodot): embutir a prévia da Erethea na Galeria, como vai estar descrito no erethea/README.md.

9. Prévia (já existe, PR da LibGodot): para mostrar um asset com o renderizador da Erethea, chamar erethea.console.exe --erethea-preview=<arquivo.glb> (não precisa de projeto). Para trocar de asset sem reiniciar, passar também --erethea-preview-control=<arquivo.txt> e escrever o caminho do novo .glb nesse arquivo (ou regravar o mesmo .glb). Para embutir pela DLL (LibGodot), siga o erethea/README.md, "Prévia para a Fornalha" (calls em ordem, argumentos e o exemplo em C de erethea/tests/libgodot/).
```

**Novos pedidos (26/11, depois de conferir a Fornalha de 26/11, commit
`2293636` do branch `claude/eloquent-brahmagupta-75ilfh`):**

```text
Pedidos da Erethea Engine para a Fornalha 3D (26/11):

10. Elo ao vivo: o "ola" da Erethea traz "projeto" (a pasta do projeto aberto no editor). Antes de pular o montar.gd porque a engine disse monta_cenas, confira se esse projeto é o que está sendo montado. Hoje, com a Erethea aberta em outro projeto, a Fornalha pula o montar.gd e ninguém monta. A Erethea agora manda "ola" de novo quando o monta_cenas muda: guarde sempre o último.

11. Mapa da bancada: a Erethea agora monta os projetos com World/mapa/mapa.json rodando o próprio montar.gd do projeto (--headless --script res://Scripts/fornalha/montar.gd), então com o editor aberto o mapa sai igual ao da Fornalha. Mantenha a linha FORNALHA_MONTAR {"ok","cenas","erros"} no fim e os caminhos de "cenas" iguais aos que o montar.gd salva.

12. Sol do mapa (opcional): no _luz_do_mapa, directional_shadow_blend_splits = true. Tira a emenda entre as cascatas da sombra, que aparece mais num mapa de 500 m. É o que a Erethea faz no mundo do blockout.

13. AGENTS.md: o servidor MCP da Erethea agora liga sozinho nos projetos da Fornalha (com game.project.json), na porta 11481. Pode tirar do guia o "ligue em Configurações do Editor › Erethea › MCP"; para desligar num projeto, editor/erethea_fornalha/mcp_server = false no project.godot.
```

**Conferido em 26/11 na Fornalha de 08:28 UTC** (commit `1320beb`): os pedidos 10
(projeto do "ola" em `engine_monta_cenas`), 11 (linha `FORNALHA_MONTAR`) e 12
(`directional_shadow_blend_splits` no sol do mapa) estão feitos. O visual anime
novo dela (`guia_visual.render = "anime"`, `anime.gdshader` e
`contorno.gdshader`) também vale nas cenas que a Erethea monta: o
`principal.gd` acha o nó `Mundo`, e os personagens trocam o material pelos
scripts da Fornalha. Pedidos mandados ao Kaiky em seguida:

```text
Pedidos da Erethea Engine para a Fornalha 3D (26/11, depois da Fornalha de 08:28 UTC):

Conferi no código de vocês os pedidos 10, 11 e 12 (projeto do "ola", linha FORNALHA_MONTAR e blend_splits no sol do mapa): estão certos. O visual anime também funciona nas cenas que a Erethea monta.

13. AGENTS.md (guia.rs, linha da Erethea): desde a Erethea 1.0.2, o servidor MCP do editor liga sozinho nos projetos com game.project.json, na porta 11481. Troque "(ligue em Configurações do Editor › Erethea › MCP, ou ERETHEA_MCP_PORT=11481)" por "(liga sozinho quando o projeto abre na Erethea 1.0.2 ou mais nova; noutra porta, ERETHEA_MCP_PORT=<porta>; para desligar num projeto, editor/erethea_fornalha/mcp_server=false no project.godot)".

14. A Erethea tem instalador publicado: https://github.com/kaikyolf29-hub/-Erethea-Engine/releases/latest/download/erethea-setup-x86_64.exe (Windows 64 bits, sem assinatura por enquanto). Instala sem perguntas com: erethea-setup-x86_64.exe /VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER /NORESTART /DIR="<pasta>" (o executável de linha de comando é <pasta>\erethea.console.exe; sem /DIR fica em %LOCALAPPDATA%\Erethea, onde a Fornalha já procura). O SHA-256 de cada versão está no campo "digest" do asset em https://api.github.com/repos/kaikyolf29-hub/-Erethea-Engine/releases/latest. Sugestões: (a) no CI do Windows da Fornalha, instalar a Erethea assim e rodar os testes de engine também nela (FORNALHA_TESTE_ERETHEA), para pegar cedo qualquer quebra da ponte; (b) em Máquina → Programas, um "Baixar" da Erethea como o do Blender e da Godot, conferindo esse SHA-256. E o ESTADO.md ainda diz que não há build da Erethea para baixar.

15. Para saber: num projeto com o mapa da bancada (World/mapa/mapa.json) e a Erethea aberta nele, a Erethea monta as cenas rodando o próprio Scripts/fornalha/montar.gd do projeto sem janela (--headless --path <projeto> --script res://Scripts/fornalha/montar.gd), como a Fornalha faz. O montar.gd tem que continuar rodando assim, sem depender de nada que só a Fornalha passa por fora (variável de ambiente ou argumento).
```

**Revisado em 27/11, antes de o Kaiky colar** (Fornalha de 26/11 às 23:04 UTC,
commit `f2d351d` do branch `claude/eloquent-brahmagupta-75ilfh`): o pedido 13
continua valendo (`guia.rs` ainda manda ligar o MCP à mão); no 14, o CI da
Fornalha ainda não usa a Erethea e o `programas.rs` só baixa o Blender e a
Godot ("a Erethea é do criador"), e o `ESTADO.md` ainda diz que não há build
para baixar; o 15 antigo já está atendido (o `montar.gd` não lê variável de
ambiente nem argumento) e virou só um aviso; a Fornalha ainda não exporta o cabelo fio a
fio como arestas soltas, e o próprio `ESTADO.md` dela diz que falta o "cabelo
fio a fio (Erethea #40) com o groom da Fornalha" para o nível AAA, então o
pedido do README ("Cabelo fio a fio") virou o novo 15. A Fornalha também pediu
algo novo à Erethea (nº 6 no `ESTADO.md` dela: visual anime nativo), que entra
nos próximos passos depois do teste. Texto que vai para o Kaiky:

```text
Pedidos da Erethea Engine para a Fornalha 3D (27/11, depois da Fornalha de 26/11 às 23:04 UTC):

13. AGENTS.md (guia.rs, linha da Erethea): desde a Erethea 1.0.2, o servidor MCP do editor liga sozinho nos projetos com game.project.json, na porta 11481. Troque "(ligue em Configurações do Editor › Erethea › MCP, ou ERETHEA_MCP_PORT=11481)" por "(liga sozinho quando o projeto abre na Erethea 1.0.2 ou mais nova; noutra porta, ERETHEA_MCP_PORT=<porta>; para desligar num projeto, editor/erethea_fornalha/mcp_server=false no project.godot)".

14. A Erethea agora tem instalador público: https://github.com/kaikyolf29-hub/-Erethea-Engine/releases/latest/download/erethea-setup-x86_64.exe (Windows 64 bits, sem assinatura por enquanto). Instala sem perguntas com: erethea-setup-x86_64.exe /VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER /NORESTART /DIR="<pasta>" (o executável de linha de comando é <pasta>\erethea.console.exe; sem /DIR fica em %LOCALAPPDATA%\Erethea, onde a Fornalha já procura). O SHA-256 de cada versão está no campo "digest" do asset em https://api.github.com/repos/kaikyolf29-hub/-Erethea-Engine/releases/latest. Com isso: (a) o CI do Windows da Fornalha pode instalar a Erethea assim e rodar os testes de engine também nela (FORNALHA_TESTE_ERETHEA), para a prova na Erethea deixar de ser só local; (b) o programas.rs pode ganhar a Erethea em Máquina → Programas, como o Blender e a Godot, conferindo esse SHA-256 (o comentário "a Erethea é do criador" era de quando não havia build público); (c) o ESTADO.md ainda diz que não há build da Erethea para baixar.

15. Cabelo fio a fio (o que o ESTADO.md de vocês diz que falta para o cabelo AAA): a Erethea já desenha o penteado fio a fio (EretheaHairStrands, desde a 1.0.0). No nível Máximo, exporte o penteado também como arestas soltas: uma malha sem faces, cada fio uma cadeia de arestas da raiz para a ponta (ponto 0 → 1, 1 → 2...), sem vértices soltos, para o glTF gravar primitivas LINES. Prenda os vértices à cabeça com o grupo de vértices e o Armature (peso 1,0 no osso head, como a malha_de_fios já faz); UV opcional. Nome da malha: <id>_hair_strands; largura do fio no nome do material, como hoje (_cabelo_fios_70 = 0,7 mm). Na Erethea, monte um EretheaHairStrands com source_mesh = a malha importada, width = a largura do material e skeleton = NodePath("..") sob o Skeleton3D do personagem. Na Godot comum, continue com os cards.

Avisos (sem nada a fazer):
- Num projeto com World/mapa/mapa.json e a Erethea aberta nele, a Erethea monta as cenas rodando o próprio montar.gd sem janela (--headless --path <projeto> --script res://Scripts/fornalha/montar.gd). Conferi: ele não depende de variável de ambiente nem de argumento. Mantenha assim.
- Pedido 6 de vocês (visual anime nativo, contorno por pós-processo e luz em faixas): anotado. Entra na Erethea depois do teste do criador; quando sair, a Erethea avisa o nome da opção para vocês ligarem quando a bíblia pedir anime.
```

**Resposta à rodada da Fornalha de 27/11** (pedido 7, pedido 6 e o teste dos
dois juntos), mandada ao Kaiky depois do PR do pedido 7:

```text
Resposta da Erethea Engine à Fornalha 3D (27/11):

PEDIDO 7 (cabelo fio a fio escuro perto da risca): achado e corrigido na Erethea 1.0.3. Não era a luz nem o construtor das fitas: no renderizador de compatibilidade, o esqueleto aplicado na placa perdia a tangente de toda malha com esqueleto (defeito da própria Godot, que também existe na 4.6.1). As fitas abrem pela tangente, então saíam de lado e metade virada para trás, e a luz de dois lados invertia a normal dessas; a coroa, onde os fios deitam, ficava escura. No Vulkan (Forward+) estava certo. Não precisa de piso de luz ambiente. De quebra, personagens com mapa de normais no renderizador de compatibilidade também ficam certos na Erethea 1.0.3 (na Godot 4.6.1 do CI de vocês o defeito continua).

PEDIDO 6 (visual anime nativo): anotado, entra depois do teste do criador. Até lá, sigam com o anime.gdshader e a casca. Quando sair, a Erethea avisa o nome da opção.

TESTE DOS DOIS JUNTOS: do lado da Erethea nada mudou em caminhos nem argumentos: erethea.console.exe em %LOCALAPPDATA%\Erethea, --headless --import, --script, --write-movie e --agent-test=<pasta> (sempre com "="), e o MCP liga sozinho na porta 11481 nos projetos com game.project.json. Usem a 1.0.3: a 1.0.2 instalada avisa e atualiza, e o link "latest" do instalador já baixa a nova. O CI da Erethea testa a cada mudança a ponte e a montagem pelo game.project.json (o herói anda), o --agent-test e o cabelo fio a fio nos dois renderizadores; o projeto de verdade de vocês (montar.gd do mapa, o humano no Máximo, os dois MCP juntos) só o teste do criador prova. Conferi no fisica.gd: com guia_visual.render = "anime" os fios não entram e os cards ficam, como esperado.
```

A Fornalha, por sua vez, tem a lista "Pedidos para a Erethea Engine" no ESTADO.md
dela (cabelo fio a fio, pele, geometria virtual, terreno, FSR, névoa de altura e
raios de luz); esses pedidos estão nas Fases 4 e 5 acima. A Fornalha acha a
Erethea em `%LOCALAPPDATA%\Erethea` (`erethea.console.exe`), que é onde o
instalador põe.

**Projetos da Fornalha com as configurações da Erethea (PR de 25/11).** A
Fornalha escreve o próprio `project.godot` (modelo em
`crates/fornalha-core/src/engine.rs` do repositório dela), sem nenhuma
configuração da Erethea, então os jogos dela rodavam com o preset `Disabled`,
iguais aos da Godot. Agora o módulo `erethea_fornalha`, ao abrir um projeto com
`game.project.json` no editor (inclusive no `--headless --import` que a
Fornalha chama), dá a ele uma vez cada configuração de projeto novo da Erethea
(`EditorNode::erethea_get_initial_settings()`, que saiu do meio da lista da
Godot no `editor_node.cpp`), guarda quais deu em
`editor/erethea_fornalha/erethea_defaults_applied` e salva o `project.godot`.
O que o projeto já mudou fica. Uma configuração nova da Erethea para projetos
novos entra nessa função e chega sozinha aos projetos da Fornalha. Não precisa
de pedido para a Fornalha.

**Materiais do glTF que a Godot ignora (PR de 25/11, em cima do anterior).** O
importador glTF da Godot descarta `KHR_materials_clearcoat`, `_anisotropy`,
`_sheen`, `_ior` e `_specular`, e a Fornalha usa coat na córnea
(`fc_humano.py`) e anisotropia e sheen no cabelo (`fc_cabelo.py`). O módulo
`modules/erethea_gltf/` (uma `GLTFDocumentExtension`) leva cada um para a
propriedade mais próxima do `StandardMaterial3D`, com
`rendering/erethea/gltf/import_material_extensions` (desligada na Godot, ligada
em projeto novo e nos da Fornalha pela lista de configurações iniciais). Detalhe
encontrado no lavapipe: coat 1,0 com rugosidade do coat perto de 0 perde o
brilho (o pico estoura em meia precisão); a conversão não passa de 0,05 para
baixo. Ver README, "Materiais do glTF que a Godot ignora". Vale propor à Godot.

## Como compilar e testar

```sh
# Linux (o que roda na nuvem; 4 núcleos, ~15 min do zero e ~4 min incremental com scu_build).
# Num contêiner novo: pip install scons zstandard prek. Sem wayland-scanner, acrescente
# wayland=no; linker=lld deixa o link mais rápido. O teste [IP] resolve_hostname falha
# em contêiner sem IPv6, o que não é problema do código.
scons platform=linuxbsd target=editor -j4 scu_build=yes tests=yes debug_symbols=no accesskit=no
E=bin/erethea.linuxbsd.editor.x86_64
$E --headless --test --test-case="*Erethea*"            # testes de unidade da Erethea
python3 erethea/tests/mcp/test_mcp.py $E                 # servidor MCP (imprime ERETHEA_MCP_OK)
python3 erethea/tests/agent_test/test_agent_test.py $E   # modo de teste
python3 erethea/tests/fornalha_link/test_fornalha_link.py $E
python3 erethea/tests/fornalha_import/test_fornalha_import.py $E
python3 erethea/tests/assistant/test_assistant.py $E      # painel de IA (imprime ERETHEA_ASSISTANT_OK)
python3 erethea/tools/rebrand.py --check
prek run --all-files                                     # estilo (ou pre-commit)
```

Os builds do CI usam `dev_mode=yes` (aviso vira erro), o que o build acima não
faz. Antes de subir C++, compile os arquivos mudados assim; os objetos ficam em
`bin/obj/` (por exemplo
`scons platform=linuxbsd target=editor dev_mode=yes accesskit=no bin/obj/modules/erethea_raytracing/`;
para o template, `target=template_release` e o objeto `.template_release.`;
para a precisão dupla, `precision=double` e `.editor.double.`).

Arquivos só do Windows (`platform/windows/`) compilam aqui com o MinGW, com o
aviso virando erro como no CI (`apt-get install -y g++-mingw-w64-x86-64-posix`
e `pip install scons`; pegue o nome do objeto na linha de comando do CI):

```sh
scons platform=windows use_mingw=yes target=editor dev_mode=yes d3d12=no angle=no accesskit=no \
    bin/obj/platform/windows/winrt_utils.windows.editor.x86_64.o
# com library_type=shared_library para o libgodot_windows.cpp
```

O CI (`.github/workflows/runner.yml`) roda as checagens de estilo, os builds de
Linux e Windows, os testes da Godot e um workflow por recurso da Erethea
(`erethea_*.yml`): marca, instalador, janela, cena de referência contra a Godot
padrão (falha se a diferença de luminância RMSE passar de 1,0), AMD FSR, XeSS,
DLSS, MCP, validações de exportação, importador e elo da Fornalha, modo de
teste. Os runners não têm placa: Vulkan roda no lavapipe e Direct3D 12 no WARP;
no Windows o editor em janela usa ANGLE (`--rendering-driver opengl3_angle`).

## Convenções dos PRs

- Branch por tarefa, PR pequeno, commits pequenos em inglês começando com
  `Erethea:` (estilo da Godot). Merge com o método "merge" para manter os
  commits.
- Corpo do PR em português, com os títulos do modelo do repositório: `### What
  problem(s) does this PR solve?` e `### Additional information`. Diga o que
  foi testado e o que não pôde set (placa, Fornalha de verdade).
- Nunca pule, desligue ou coloque em quarentena um teste para o CI passar.
  Nunca faça merge com o CI vermelho. No máximo uma nova tentativa por job que
  falhou por instabilidade; se repetir, investigue.
- Módulo novo precisa de linhas no `.github/CODEOWNERS` (e
  `/erethea/tests/**/*.py` já tem dono). Atualize a tabela "Onde mexer" e a
  linha de CI do `CLAUDE.md` e a seção do recurso em `erethea/README.md`.
- O `codespell` reescreve palavras em português (como "nome", "comercial"):
  acrescente em `ignore-words-list` no `pyproject.toml`.
- Nunca rode `--doctool` junto com `--gdscript-docs` (escreve XML na raiz).
  Classe nova exposta pede o XML em `doc/classes` ou no `doc_classes` do
  módulo.

## Como trabalhar com sessões em paralelo

Pedido do Kaiky em 23/11: a sessão principal (Opus, esforço extra) coordena e
revisa; tarefas bem delimitadas vão para sessões Sonnet, que custam menos da
cota dele. Assim rendeu: PRs #26, #27, #29, #31 e #32 foram feitos por elas e
revisados aqui antes do merge.

- **Abrir**: ferramenta `create_session` do servidor `claude-code-remote`, com
  `model: claude-sonnet-5-5`, `source_url` do repositório, `outcome_branch`
  próprio (`claude/erethea-<tarefa>`) e tags `erethea`, `erethea-worker`.
- **O que pôr nas instruções** (em português, completas, porque a sessão nova
  não sabe nada): ler o `CLAUDE.md` e o `HANDOFF.md`; a tarefa com os
  arquivos e as APIs já conferidos por você ("leia o código; não invente
  API"); o que já existe na Fornalha (para não duplicar); recurso novo
  desligado por padrão; código e commits em inglês com "Erethea:", trechos
  em arquivos da Godot com `// Erethea:`; toda classe, propriedade ou
  configuração nova (inclusive configuração do editor) precisa de doc no XML
  (`doc/classes/` ou `doc_classes` do módulo), conferida com
  `--doctool .` **sem** `--no-docbase`; teste que usa áudio precisa de
  `[Audio]` no nome; os comandos de build e de teste (só `*Erethea*` e os
  testes novos, para poupar cota); as pastas que outras sessões estão
  mexendo; PR para `main` em português com os títulos do modelo, dizendo o
  que foi testado e o que não; **não fazer merge**; acompanhar o CI até o
  fim; avisar a sessão principal com `send_message` (número do PR, CI e um
  resumo).
- **Revisar** (sempre, antes do merge): `git diff origin/main...<branch>`;
  mudanças em arquivos da Godot pequenas e marcadas; desligado por padrão;
  cena de referência igual à da Godot com as configurações padrão; testes que
  provam algo (que falhariam sem a mudança); depois de um `git merge` da
  main no branch, confira que o diff de três pontos só tem o que você
  revisou. Pequenos ajustes: peça à própria sessão (`send_message`).
- **Merge**: só com o CI inteiro verde (os 32 checks, mais os novos);
  `merge_method: merge`. Uma nova tentativa no máximo para as falhas
  conhecidas (abaixo), nunca para outra coisa.
- **Cota**: quando o limite de 5 horas acaba, todas as sessões param (aparece
  "usage_limit_reached"). Quando voltar, mande `send_message` para cada uma
  continuar de onde parou. No máximo duas sessões Sonnet de cada vez.
- **Bom para Sonnet**: tarefas com modelo pronto no repositório (um efeito de
  pós-processamento novo, uma opção de configuração, um passo de CI). **Faça
  você**: o que mexe fundo no renderizador ou no driver (ray tracing, DLSS no
  Vulkan, geometria densa) e o desenho de recursos novos.

## Falhas conhecidas do CI

- Barra de título no Windows: o editor fechou com `0xC0000409` cerca de 10 s
  depois de abrir o `smoke_project`, duas vezes no mesmo artefato antes e de
  novo em 23/11 (PR #29, que não mexe na janela); a nova tentativa passou. É um
  "fast fail" (abort, parâmetro inválido do CRT ou estouro de pilha), que o
  tratador de crash da Godot não vê, e o build do CI não tem PDB. Em 23/11 o
  teste não achou os eventos do Windows porque olhava logo depois da queda;
  agora espera até 30 s por eles, e o `erethea_window.yml` pede ao Windows um
  minidump (LocalDumps) em `dumps/` no artefato `erethea-window-test`. Se
  acontecer de novo, o evento 1000 diz o módulo e o deslocamento, e o 1001 o
  código do fast fail; comece por aí (tarefa aberta).
  **25/11: aconteceu de novo duas vezes seguidas** (#40 e #42; as novas
  tentativas passaram), sempre uns 10 s depois de o editor abrir o
  `smoke_project` pela primeira vez, e **sem evento nenhum do Windows nem
  dump** (no mesmo tipo de executor, a queda da LibGodot deixou os eventos).
  O editor já descarrega a saída a cada linha (`flush_stdout_on_print.debug`),
  então ele não imprimia nada antes de cair. Agora o teste abre esse editor com
  `--verbose` e prende a ele o ProcDump da Sysinternals (`-e`, que pega o fast
  fail como depurador), com o dump MiniPlus em `dumps/` e o log do ProcDump
  (`procdump-editor.log`, que já diz o código e o endereço) no artefato. Na
  próxima falha, leia esse log; para o dump no Linux, `pip install minidump`
  dá a lista de módulos e o registro da exceção.
- Instalador, passo "Update silently": travou quatro vezes (duas antes do
  PR #23, duas em 23/11 mesmo com o limite de 4 minutos dele), sempre além do
  limite do passo e do job e sem log nenhum, nem dos passos anteriores; passou
  em todas as novas tentativas. Esse é o jeito do executor do GitHub quando um
  processo aberto pelo passo sobrevive a ele segurando a saída do passo: espera
  essa saída acabar para sempre. O `Start-Process` passava a saída do passo ao
  instalador (e ao que ele abre), e o editor reaberto ficava vivo quando o
  passo não o achava. Correção (PR #28): o instalador abre por ShellExecute,
  sem herdar nada do passo, o editor é procurado pelo caminho via
  `Win32_Process`, e tudo que a atualização abriu é fechado no fim (`finally`),
  com a lista impressa no log. O job agora tem 20 minutos. **Não resolveu**:
  em 23/11 travou de novo no PR #30, já com o #28 (no total, umas 4 em cada 10
  execuções, antes e depois). Então é o próprio executor que para de
  responder durante o passo (nem o limite do passo funciona), e não o script.
  Experimento 2 (PR #30): o editor que o instalador reabre é fechado assim que
  aparece, antes de montar a parte gráfica (ele abre com o renderizador padrão
  num executor sem placa de vídeo; o teste da janela força o ANGLE por isso).
  Conte as próximas execuções (a primeira, no próprio #30, passou; os PRs
  #31 e #32 passaram com o script anterior): se não travar mais em umas 8, a
  causa é essa inicialização gráfica; se travar, a suspeita passa ao instalador (o Restart
  Manager do `/CLOSEAPPLICATIONS`, que pode querer fechar o Explorer, que
  segura o ícone do `erethea.exe`).
  **25/11: travou de novo no #45** (passo "Update silently, like the editor
  does" parado até o job ser cancelado aos 25 min; os passos anteriores
  passaram). O experimento 2 não resolveu. Próximo experimento: tirar o
  `/CLOSEAPPLICATIONS` (ou trocar por `/NOCLOSEAPPLICATIONS`) só no passo do
  teste e contar de novo; se parar de travar, a correção vai para o
  instalador de verdade, fechando o editor antes de instalar.
- **Investigação de 26/11** (branch `claude/erethea-window-stress`, que não
  entra no `main`: dois workflows só de investigação, disparados por push
  nesse branch, que usam o editor e o instalador já compilados de uma rodada
  do `main` com `run-id`):
  - janela: `editor_stress.ps1` abriu o editor 60 vezes (gerenciador de
    projetos e depois o editor no `smoke_project` com a primeira importação,
    no ANGLE, metade sem os dados do editor) com o ProcDump preso: **nenhuma
    queda**. A queda só apareceu no roteiro inteiro do `title_bar_test.ps1`,
    onde o ProcDump continua preso; espere o dump da próxima;
  - instalador: `installer_update_stress.ps1` fez 10 atualizações seguidas
    por máquina, duas com `/CLOSEAPPLICATIONS` e duas sem. As duas com e uma
    sem passaram as 10 (uns 9 s cada); **a outra sem travou**: o passo passou
    do próprio limite de 30 min sem acabar, e o job foi cancelado aos 55 min
    **sem log nenhum**, nem dos passos que tinham passado, igual ao CI. Então **não é o
    `/CLOSEAPPLICATIONS`** (o experimento 3 está descartado), e é o executor
    inteiro que para, não o script. Sobra a suspeita de o editor que o
    instalador reabre (`/update=1`) começar com o renderizador padrão num
    executor sem placa. Segundo experimento: 20 atualizações sem `/update=1`
    (o instalador não reabre o editor) e 40 aberturas só do `erethea.exe`
    instalado, sem instalador: **nenhuma travou**. Somando, travou 1 em umas
    80 atualizações seguidas, enquanto no CI o passo trava em umas 4 de 10
    execuções, sempre na primeira atualização depois de instalar. A suspeita
    agora é o estado da máquina logo depois da instalação e do primeiro uso
    do editor, não a atualização em si. Terceiro experimento: 24 ciclos de
    desinstalar, instalar, abrir o projeto com o editor instalado e atualizar
    (`/CLOSEAPPLICATIONS /update=1`, igual ao CI): **nenhum travou**;
  - janela, terceira rodada: o `title_bar_test.ps1` inteiro 24 vezes (3
    máquinas × 8, projeto novo e sem os dados do editor em cada vez, ProcDump
    preso): **nenhuma queda**;
  - **conclusão**: fora da rodada completa do CI (com os builds e dezenas de
    jobs da mesma execução), nenhuma das duas falhas aparece: 0 quedas em 84
    aberturas do editor e 1 travamento em umas 100 atualizações. É o
    ambiente do executor, não o código da Erethea; nenhum usuário as vê. O
    combinado continua: refaça só o job que falhou e nunca faça merge com
    ele vermelho. O ProcDump fica no teste da janela: se a queda voltar, o
    dump vem no artefato `erethea-window-test`. Parei de investigar aqui; o
    branch `claude/erethea-window-stress` fica para quem quiser continuar. Para o usuário de
    verdade nada muda (num PC com placa o editor reabre normal; a atualização
    de 1.0.0 para 1.0.1 é o passo 11 do teste do Kaiky).
- Rodar de novo um job reaproveita o artefato do build da mesma execução; para
  um build novo, suba um commit.
- **28/11: travou muito mais.** O passo "Update silently" travou na rodada do
  `main` do #64, na primeira tentativa do #66 e do #67 e nas três primeiras do
  #68 (sempre no mesmo passo, com os anteriores passando). As três do #68
  usaram o mesmo artefato do build (refazer um job não compila de novo), como
  na queda do teste da janela que só passou com um build novo. Então a
  próxima tentativa vem de um build novo. O Kaiky decidiu (28/11) que, quando
  só esse job trava nesse passo, ele é refeito até passar; travando em outro
  passo, investigue.

## Detalhes técnicos úteis

- Painel de IA (`modules/erethea_assistant/`): os provedores só montam pedidos e
  leem respostas (`erethea_assistant_providers.*`, testáveis sem editor); o painel
  (`editor/erethea_assistant_dock.*`) faz o laço pergunta → ferramentas →
  resultados com `HTTPRequest`; o desfazer fica em `editor/erethea_assistant_undo.*`.
  As ferramentas vêm do `EretheaMcpPlugin::get_singleton()->call_tool_local()`.
- Servidor MCP do editor (`modules/erethea_mcp/`): HTTP só em 127.0.0.1, porta
  11481 (a Fornalha usa 11480, o Ignis 11470), desligado por padrão
  (Configurações do Editor `erethea/mcp/enabled` ou variável
  `ERETHEA_MCP_PORT`). Mudanças passam pelo desfazer como "MCP: ...". Chamadas
  que respondem depois terminam por `server.finish_call`; o servidor desiste
  depois de 60 s.
- Projetos da Fornalha (repositório público `kaikyolf29-hub/fornalha`, branch
  `claude/confident-sagan-6m7nvt`): a pasta do projeto é um projeto Godot com
  `game.project.json`; personagens em `Characters/<id>/<id>.glb` (com
  `<id>.forja.json`, altura em `estatisticas.altura_m`), inimigos em
  `Enemies/<id>/<id>.glb`, blockout em `World/`, scripts da Fornalha em
  `Scripts/fornalha/` (jogador, inimigo, montar, `teste_automatico`), add-on
  `addons/fornalha_ponte`, recibos de licença em JSON por linha. A Fornalha
  acha a Erethea em `%LOCALAPPDATA%\Erethea` (ou `FORNALHA_ERETHEA`) e usa
  `--headless --import`, `--script` e `--write-movie`: avise se a Erethea mudar
  algum desses.
- Ignis: `kaikydev1-jpg/Ignis`, API compatível com OpenAI na porta 11470
  (`/v1/chat/completions`, `/v1/models`, `/motor/estado`).
- Godot 4.8 e armadilhas que já custaram tempo: `callable_mp` está em
  `core/object/callable_mp.h`; `Script` não tem `is_valid()`; o constructor de
  cópia de `LocalVector` é explícito; `ProcessID` fica em
  `core/os/process_id.h`; o GCC recusa atributo em definição de função inline
  (declare com `_PRINTF_FORMAT_ATTRIBUTE_2_0` e defina no `.cpp`);
  `MAX<T>(a, 1)` dá aviso de sinal, use `MAX(a, T(1))`; no `.tscn`, o
  `Transform3D(...)` é por linhas da base, não por colunas.
- Arguments desconhecidos `--foo=bar` ficam em `OS::get_cmdline_args()`; use
  sempre a forma com `=` (um argumento solto vira a cena a abrir).
- O proxy da nuvem bloqueia baixar artefatos do GitHub Actions: imprima o
  diagnóstico no log do job.
