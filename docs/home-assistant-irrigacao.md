# Home Assistant — Irrigação TerraSmart

Documento de referência das automações de irrigação no Home Assistant (HA) do
Terrasmart. Leia antes de alterar helpers, automações, dashboard ou o
relacionamento com o firmware/MQTT.

- HA: 2026.11.3, fuso `America/Sao_Paulo`.
- Firmware relacionado: `src/relay_node.cpp` (válvulas 101/102) e
  `docs/multi-gateway-protocol-v1.md` (tópicos MQTT).
- Última atualização: 2026-12-01 (ciclo manual por botões, tempo de
  enchimento manual configurável de 0–30 min — com 0, pula o enchimento e
  inicia o setor direto —, tempo de recuperação do reservatório configurável
  de 0–30 min — com 0, desliga a bomba do poço, se ligada, e inicia o setor B
  imediatamente —, trava de sobreposição inclusive durante o
  enchimento agendado, correção do serviço `input_button.press`, dashboard
  detalhado e dashboard "Overview personalizado" com strategy built-in
  `home-overview` e favoritos apenas de status; limpeza de comando MQTT
  retido, desligamento com retry/confirmação nos setores A/B e na emergência,
  rede de segurança auto-off e remoção da automação de sequência antiga;
  Overview personalizado definido como dashboard principal do sistema;
  cancelamento manual por `script.cancelar_irrigacao`, botão no
  `irrigacao-painel` e correção da nota sobre `automation.turn_off`).

## Onde fica a configuração

As automações, helpers e dashboards são armazenados pelo próprio HA (storage
mode). Este documento é a fonte canônica versionada; o HA não versiona
configuração, apenas gera backups. Sempre atualize este arquivo junto com
qualquer mudança no HA.

## Máquina de estados

`input_select.estado_da_irrigacao` (id `estado_da_irrigacao`), opções:

| Opção | Significado |
|---|---|
| `ocioso` | Sistema em repouso; único estado que aceita novo ciclo |
| `enchendo_reservatorio` | Enchimento manual em andamento (tempo de `input_number.tempo_de_enchimento_manual`; padrão 14 min; com 0, o estado não é usado) |
| `setor_a` | Irrigando setor A (ciclo completo) |
| `setor_a_manual` | Irrigando setor A (ciclo manual isolado) |
| `recuperando` | Intervalo entre setores; tempo de `input_number.tempo_de_recuperacao_do_reservatorio` (padrão 5 min; com 0, desliga a bomba do poço, se ligada, e inicia B) |
| `setor_b` | Irrigando setor B |
| `erro` | Falha de válvula ou de confirmação de OFF no cancelamento; automação de emergência assume |

## Entidades principais

- `input_boolean.irrigacao_em_execucao`: ciclo em andamento.
- `input_boolean.status_setor_a` / `status_setor_b`: confirmação das válvulas
  via MQTT (`terrasmart/data`, ids 101/102).
- `switch.bomba_irrigacao_switch`: bomba de irrigação (Tuya).
- `switch.bomba_poco_switch`: bomba do poço (Tuya, device
  `a4f05621ab7eff3c340e9a15e81c666d`, área `poco`).
- `input_button.irrigar_setor_a` / `irrigar_setor_b` /
  `irrigar_ciclo_completo`: comandos manuais.
- `script.cancelar_irrigacao`: cancela o ciclo/recuperação/enchimento em
  andamento, desliga bombas, envia OFF A/B com retry e só volta a `ocioso`
  quando A/B confirmam `off`; caso contrário, vai para `erro`. Também pode ser
  executado com o sistema ocioso para normalizar o estado.
- `input_number.tempo_de_enchimento_manual`: tempo do enchimento dos comandos
  manuais (0–30 min, passo 1, padrão 14, slider). `0` pula o enchimento: não
  liga a bomba do poço e inicia o setor diretamente. Usado por
  `automation.irrigacao_manual_botoes`; o valor é lido no início do comando,
  então alterações durante um enchimento não afetam o ciclo em andamento.
- `input_number.tempo_de_recuperacao_do_reservatorio`: tempo da recuperação
  entre setores (0–30 min, passo 1, padrão 5, slider). `0` desliga a bomba do
  poço se estiver ligada e inicia o setor B imediatamente. Com valor maior que
  0, a bomba permanece ligada durante a recuperação (quando o enchimento
  inicial foi >0 ou o ciclo é agendado) e é desligada ao final. O valor é lido
  no início da recuperação; alterações durante a espera não afetam o ciclo em
  andamento. Usado por `automation.recupera_nivel_reservatorio`.
- `input_number.tempo_irrigacao_setor_a` / `_b`: existem, mas **não são
  usadas** — os tempos dos setores são fixos (11 min por setor). O enchimento
  agendado continua fixo em 14 min 10 s; a recuperação usa o helper acima.

## Automações

| Automação | unique_id | Papel |
|---|---|---|
| `automation.tempo_de_encher_reservatorios` | 1789327365641 | 07:44 e 17:00: liga bomba do poço, espera 14 min 10 s e liga `irrigacao_em_execucao` |
| `automation.iniciar_irrigacao` | 1788997191735 | `irrigacao_em_execucao` ligado + `ocioso` → estado `setor_a` |
| `automation.irrigar_setor_a` | 1789002789538 | Aciona válvula A (5 tentativas), liga bomba de irrigação, 11 min, desliga A/B com retry/confirmação; manual → `ocioso`, agendado → `recuperando` |
| `automation.recupera_nivel_reservatorio` | 1789003093352 | Espera `input_number.tempo_de_recuperacao_do_reservatorio` (0–30 min; 0 = sem espera), desliga a bomba do poço se ligada, estado `setor_b` |
| `automation.irrigar_setor_b` | 1789003466703 | Aciona válvula B, 11 min, desliga bombas/válvulas com retry/confirmação, estado `ocioso` |
| `automation.emergencia_erro_na_irrigacao` | 1789686893489 | Estado `erro` → desliga bombas (inclui área `poco`) e válvulas com retry/confirmação; só volta a `ocioso` se A/B confirmarem OFF |
| `automation.irrigacao_rede_de_seguranca` | 1795829639217 | Válvula A/B ligada por 2 min com estado `ocioso` e `irrigacao_em_execucao` off → desliga A/B com retry e notifica; no boot verifica após 30 s |
| `automation.status_setor_a` | 1789595255983 | MQTT `terrasmart/data` id 101 → `status_setor_a` |
| `automation.terrasmart_status_setor_a` | 1789586479337 | MQTT `terrasmart/data` id 102 → `status_setor_b` |
| `automation.irrigacao_manual_botoes` | 1795786338231 | Botões manuais: valida estado/bomba, enche pelo tempo de `input_number.tempo_de_enchimento_manual` (padrão 14 min; 0 = inicia o setor direto, sem ligar a bomba do poço) e inicia setor A, B ou ciclo completo |

## Script de cancelamento

`script.cancelar_irrigacao` (alias "Irrigação - cancelar", `mode: single`,
`max_exceeded: silent`):

1. Lê quais das automações de ciclo estavam `on`: `iniciar_irrigacao`,
   `irrigar_setor_a`, `recupera_nivel_reservatorio`, `irrigar_setor_b`,
   `irrigacao_manual_botoes` e `tempo_de_encher_reservatorios`.
2. Para cada uma, chama `automation.turn_off` com `stop_actions: true` e
   religa em seguida somente as que estavam `on` (preserva automações
   desabilitadas). Não altera `emergencia_erro_na_irrigacao` nem
   `irrigacao_rede_de_seguranca`.
3. Desliga as bombas de irrigação e do poço e envia
   `[{"id":102,"data":0},{"id":101,"data":0}]` em `terrasmart/command`
   (QoS 1, `retain: false`) por até 5 tentativas/3 s.
4. Desliga `input_boolean.irrigacao_em_execucao`; se A/B confirmarem `off`,
   muda para `ocioso` e notifica; se não, muda para `erro` e notifica
   (mobile + persistente), deixando a emergência atuar.

`automation.turn_off` interrompe a execução em curso por padrão
(`DEFAULT_STOP_ACTIONS = True`); o script passa `stop_actions: true`
explicitamente.

## Fluxos

### Agendado (07:44 / 17:00)

1. `tempo_de_encher_reservatorios` liga a bomba do poço e aguarda 14 min 10 s
   (a trava nova ignora o ciclo se o estado não for `ocioso`).
2. Liga `irrigacao_em_execucao` → `iniciar_irrigacao` muda para `setor_a`.
3. Setor A (11 min) → `recuperando` (tempo de
   `input_number.tempo_de_recuperacao_do_reservatorio`; 0 = desliga a bomba do
   poço, se ligada, e inicia B) → setor B (11 min) → `ocioso`.

### Manual (botões)

1. Botão pressionado com estado `ocioso`, bomba do poço desligada e sem
   enchimento agendado em andamento. Se o tempo for maior que 0, a bomba do
   poço também precisa estar disponível.
2. Se o tempo em `input_number.tempo_de_enchimento_manual` for maior que 0:
   estado → `enchendo_reservatorio`, bomba do poço ligada pelo tempo definido.
   Se for 0, o enchimento é ignorado e a bomba do poço não é ligada.
3. Roteamento: setor A → `setor_a_manual` (bomba do poço segue ligada);
   setor B → desliga a bomba do poço (se ligada) e vai para `setor_b`;
   completo → `setor_a`.
4. Ao final: setor A manual desliga bomba do poço e volta a `ocioso`; setor B e
   ciclo completo usam a cadeia existente. No ciclo completo, a recuperação
   usa `input_number.tempo_de_recuperacao_do_reservatorio`; com 0, a bomba do
   poço é desligada (se ligada) e o setor B inicia direto.
5. Notificações mobile: início, ocupado, bomba indisponível, conclusão/erro e
   timeout. Ciclos agendados continuam sem notificação mobile nova.

### Cancelamento manual

1. O botão "Cancelar irrigação" no `irrigacao-painel` (com confirmação) chama
   `script.cancelar_irrigacao`.
2. O script interrompe as automações de ciclo que estiverem em execução,
   religa as que estavam `on`, desliga as bombas, envia OFF A/B com retry e
   confirma o fechamento.
3. Sucesso: estado `ocioso` e notificação. Falha: estado `erro` e a automação
   de emergência assume. Com o sistema ocioso, o script apenas normaliza
   bombas/válvulas e o estado, sem abrir nada.

### Rede de segurança

1. Dispara se `status_setor_a` ou `status_setor_b` ficar `on` por 2 min com
   estado `ocioso` e `irrigacao_em_execucao` `off`, ou no boot do HA após 30 s
   nessas condições.
2. Desliga bomba de irrigação, área `poco` e envia OFF de A/B (até 5 tentativas,
   QoS 1, `retain: false`).
3. Se A/B confirmarem `off`, notifica e mantém `ocioso`. Se não confirmarem,
   muda para `erro`, notifica e a emergência tenta novamente.

## Dashboards

- `irrigacao-painel` (storage mode): dashboard detalhado em
  `/irrigacao-painel/irrigacao`, com status, botões, controle do tempo de
  enchimento (`input_number.tempo_de_enchimento_manual`, 0 = pular), controle
  do tempo de recuperação (`input_number.tempo_de_recuperacao_do_reservatorio`,
  0 = imediato), confirmação e o botão "Cancelar irrigação"
  (`script.cancelar_irrigacao`) ao final dos comandos manuais.
- `overview-personalizado` (storage mode): dashboard "Overview personalizado"
  na sidebar, em `/overview-personalizado/overview`. A view usa a strategy
  built-in `home-overview` diretamente, sem recurso customizado. A seção de
  favoritos mostra apenas status (cerca elétrica e estados da irrigação); os
  controles de tempo e os botões ficam no `irrigacao-painel`. Resumos
  (Updates, Repairs, Devices discovered, Weather etc.), favoritos e áreas
  continuam sendo gerados dinamicamente pelo HA.
- Dashboard principal do sistema: `overview-personalizado` (definido em
  2026-11-27 via `frontend/set_system_data`, key `core`, `default_panel`).
  Cada usuário ainda pode sobrescrever em Perfil > Aparência > Dashboard; nesse
  caso o padrão pessoal vence o principal do sistema.
- O recurso inline `home-overview-irrigation` foi removido em 2026-12-01
  (id antigo `2d4fd533eaf74e31b7acbfd9f0d12745`). Não há mais strategy
  customizada nem dependência de carregamento sob demanda; o overview usa
  somente a strategy built-in, então não precisa de hard refresh após mudança
  de configuração.
- O Overview novo (Home dashboard, em `/home/overview`) continua built-in e
  system-managed: não aceita views/cards adicionais. Não edite o default
  Lovelace esperando que apareça nele.
- `irrigacao-resumo` foi removido por ser redundante com `irrigacao-painel`.

### Configuração do dashboard `overview-personalizado`

```yaml
views:
  - title: Overview
    path: overview
    icon: mdi:view-dashboard
    strategy:
      type: home-overview
      favorite_entities:
        - switch.cerca_eletrica_ligar_desligar_socket_1
        - input_select.estado_da_irrigacao
        - input_boolean.irrigacao_em_execucao
        - switch.bomba_poco_switch
        - switch.bomba_irrigacao_switch
        - input_boolean.status_setor_a
        - input_boolean.status_setor_b
      hide_suggested_entities: true
      hide_welcome_message: true
```

Os `favorite_entities` são a lista de status exibida na seção de favoritos,
na ordem acima. `hide_suggested_entities: true` evita que sugestões de
controle (incluindo os tempos de enchimento/recuperação) apareçam no overview;
`hide_welcome_message: true` remove o cabeçalho de boas-vindas. Para mudar a
lista, edite a configuração da view no dashboard.

### Estratégia do overview

- A estratégia é a built-in `home-overview`, a mesma usada pelo Overview novo.
  Ela gera favoritos, resumos (Updates, Repairs, Devices discovered, Weather),
  atalhos e áreas; o HA mantém esses blocos atualizados automaticamente.
- Se uma atualização do HA mudar a strategy built-in, o overview pode mudar de
  aparência; o `irrigacao-painel` não depende dela.
- Os tiles de favoritos são interativos: tocar em `switch`/`input_boolean`
  alterna o estado. O built-in não tem opção nativa de "somente leitura"; para
  isso, use sensores espelho ou uma view `sections` com card `entities` e
  `tap_action: none`.
- Não há `input_button.press` no overview; os botões manuais ficam apenas no
  `irrigacao-painel`.

## Riscos e limitações conhecidos

1. **Bomba do poço indisponível**: com tempo de enchimento > 0, o botão manual
   aborta com notificação; com 0, a disponibilidade não é exigida (a bomba não
   é usada) e o setor inicia direto. A automação agendada **não** verifica
   disponibilidade (comportamento existente). Se o Tuya cair, o ciclo agendado
   pode seguir sem enchimento.
2. **Delay de enchimento/recuperação perdido em restart do HA**: a bomba do
   poço pode ficar ligada. Vale para o agendado (14 min 10 s fixo), o manual
   quando o tempo é > 0 e a recuperação quando o tempo é > 0. Com 0 não há
   delay. Melhoria futura: `timer` helper com desligamento após restart ou
   checagem de segurança no boot.
3. **Cancelamento manual**: `script.cancelar_irrigacao` interrompe as
   automações de ciclo com `automation.turn_off` e `stop_actions: true`
   (`automation.turn_off` interrompe a execução em curso por padrão;
   `DEFAULT_STOP_ACTIONS = True` no HA 2026.11.3), religa as que estavam `on`,
   desliga bombas e envia OFF A/B com retry. Ele só retorna a `ocioso` após
   A/B confirmarem `off`; se não confirmarem, vai para `erro` e a emergência
   atua. Limitações: o desligamento das bombas é apenas comando (não há
   feedback independente de corrente/estado) e o cancelamento depende dos
   status MQTT A/B; não altera as automações de emergência e de rede de
   segurança.
4. **Sobreposição agendado × manual**: tratada. O manual só inicia em `ocioso`,
   com a bomba do poço desligada e sem o enchimento agendado em execução; o
   agendado ignora o ciclo se o estado não for `ocioso` e notifica. A guarda
   cobre também a janela de 14 min do enchimento agendado, em que o estado
   permanece `ocioso`.
5. **Erro sem confirmação de OFF**: `emergencia_erro_na_irrigacao` só volta a
   `ocioso` quando A e B confirmam `off`; caso contrário, permanece em `erro` e
   notifica. A espera do manual observa os dois estados.
6. **`device_id` × `entity_id`**: automações antigas acionam a bomba do poço por
   `device_id`; o código novo usa `entity_id`. Ao editar, prefira `entity_id` e
   mantenha o comportamento.
7. **`wait_template` desabilitado e com typo** em
   `tempo_de_encher_reservatorios`: referencia `switch.bomba_do_poco` (não
   existe). Inofensivo hoje; corrigir apenas com teste de bancada.
8. **Tempos fixos**: apenas os tempos dos setores A/B (11 min) continuam
   fixos; `input_number.tempo_irrigacao_setor_a/b` não são usados. O
   enchimento manual usa `input_number.tempo_de_enchimento_manual` (0–30 min,
   padrão 14; com 0, pula o enchimento e inicia o setor direto). A recuperação
   usa `input_number.tempo_de_recuperacao_do_reservatorio` (0–30 min, padrão 5;
   com 0, desliga a bomba do poço, se ligada, e inicia B). O agendado segue
   fixo em 14 min 10 s para o enchimento inicial.
9. **Notificações**: o manual usa `notify.mobile_app_lerotophone`. O agendado
   mantém as notificações persistentes existentes. Evite duplicar avisos.
10. **Dashboards**: `irrigacao-painel` e `overview-personalizado` são storage
    mode. O `overview-personalizado` usa a view strategy built-in
    `home-overview` diretamente, com favoritos restritos a status e
    `hide_suggested_entities: true`; não há recurso customizado. Se o HA mudar
    a strategy built-in, o overview pode mudar de aparência; o painel
    detalhado não depende dela. O Overview novo (Home dashboard) é
    built-in/system-managed e não aceita views/cards; não tente editá-lo pelo
    default Lovelace. Botões têm confirmação para evitar toque acidental.
11. **Teste real** exige a bomba do poço online: ~25 min por setor; com a
    recuperação padrão de 5 min, o ciclo completo leva ~41 min (varia conforme
    o helper de recuperação). O gatilho dos botões e o caminho "já em execução"
    foram validados em 2026-11-27; o ciclo real (enchimento + setores) ainda
    não foi executado. O caminho de aborto por bomba indisponível não pôde ser
    re-testado porque a bomba voltou online.
12. **Comando MQTT retido no tópico legado**: o gateway antigo assina
    `terrasmart/command` e reenvia comandos retidos ao reconectar, podendo
    ligar válvulas fora do ciclo. As automações publicam com `retain: false`;
    se houver acionamento fora de hora, limpe o retido com payload vazio
    (`retain: true`) e envie OFF. O firmware novo usa tópicos privados e não
    sofre esse replay, mas a migração ainda não foi feita.
13. **Rede de segurança depende dos status MQTT**: a automação
    `irrigacao_rede_de_seguranca` só detecta válvula ligada se
    `status_setor_a/b` estiverem `on`. Se o gateway ficar mudo com a válvula
    fisicamente aberta, não há como detectar. O OFF usa o mesmo comando legado;
    se não confirmar, o estado vai para `erro` e a emergência tenta novamente.

## Checklist de teste

- [ ] Com bomba do poço `unavailable` e tempo > 0, pressionar um botão:
      notificação de aborto, estado continua `ocioso`.
- [ ] Com bomba do poço `unavailable` e tempo 0, iniciar um setor: deve
      prosseguir sem ligar a bomba do poço.
- [ ] Pressionar durante execução: notificação "já em execução".
- [ ] Setor A manual: enchimento, `setor_a_manual`, válvula A, 11 min, bomba do
      poço desligada, `ocioso`, notificação de conclusão.
- [ ] Setor B manual: enchimento, bomba do poço desligada, `setor_b`, 11 min,
      `ocioso`, notificação de conclusão.
- [ ] Ciclo completo manual: A → recuperando (tempo do helper) → B → `ocioso`.
- [ ] Com enchimento >0, ajustar a recuperação para 10 min e confirmar que a
      bomba do poço permanece ligada durante o intervalo e desliga antes de B;
      restaurar 5 min.
- [ ] Ajustar a recuperação para 0 min e confirmar que a bomba do poço desliga
      (se ligada) e B inicia imediatamente; restaurar 5 min.
- [ ] Com enchimento 0 e recuperação 0, o ciclo completo não liga a bomba do
      poço e inicia A/B direto.
- [ ] Agendado às 07:44/17:00 com estado `ocioso`: comportamento inalterado.
- [ ] Agendado com ciclo manual em andamento: ciclo ignorado + notificação.
- [ ] Pressionar durante o enchimento agendado (07:44–07:58 / 17:00–17:14):
      notificação e nenhum novo ciclo.
- [ ] Pressionar com a bomba do poço já ligada: notificação e nenhum novo
      ciclo.
- [ ] Gateway reconectado: válvulas permanecem OFF (sem replay de comando
      retido).
- [ ] Falha simulada de OFF: automação tenta 5x, vai para `erro` e a
      emergência só volta a `ocioso` após confirmação.
- [ ] Cancelamento durante ciclo real: acionar "Cancelar irrigação",
      confirmar bombas OFF, A/B OFF, estado `ocioso`, automações de ciclo
      religadas e notificação.
- [x] Cancelamento com A/B já OFF (ocioso): confirmar `ocioso`, bombas OFF e
      automações de ciclo `on` (teste a seco executado em 2026-12-01).
- [x] Cancelar com uma automação de ciclo desabilitada: ela deve permanecer
      desabilitada (testado com `automation.irrigar_setor_b` em 2026-12-01).
- [ ] Falha simulada no cancelamento: após 5 tentativas, estado `erro`,
      notificação e emergência; restaurar status/estado.
- [ ] Rede de segurança: simular `status_setor_a` `on` com estado `ocioso`;
      após 2 min A/B são desligadas e há notificação.
- [ ] Rede de segurança no boot: reiniciar o HA com status `on` e estado
      `ocioso`; após 30 s A/B são desligadas.
- [ ] Ajustar `input_number.tempo_de_enchimento_manual` para 10 min, iniciar
      um comando manual e confirmar que o enchimento dura o valor escolhido;
      restaurar 14 min.
- [ ] Ajustar o tempo para 0 min, iniciar um comando manual e confirmar que a
      bomba do poço não liga e o setor inicia direto; restaurar 14 min.
- [ ] Dashboard `overview-personalizado`: a cerca elétrica e os status da
      irrigação aparecem nos favoritos; resumos/clima e áreas continuam
      visíveis; não há sliders nem botões de irrigação no overview.
- [ ] Dashboard principal: abrir o HA e confirmar que o `overview-personalizado`
      é o dashboard inicial; testar em outro usuário sem override pessoal.
- [ ] Dashboard `irrigacao-painel`: controles de tempo, botões, confirmação e
      status.

### Testes executados

- 2026-11-27: gatilho dos 3 `input_button` validado via `input_button.press`
  (trace de `automation.irrigacao_manual_botoes`).
- 2026-11-27: caminho "já em execução" validado (estado
  `enchendo_reservatorio` → notificação/parada; estado restaurado para
  `ocioso`).
- 2026-11-27: detectada janela de sobreposição durante o enchimento agendado
  (estado permanece `ocioso`); adicionadas guardas por `current` da automação
  agendada e por bomba do poço já ligada (não testadas ao vivo).
- 2026-11-27: dashboard `overview-personalizado` criado
  (`/overview-personalizado/overview`) com a strategy customizada
  `home-overview-irrigation`; recurso inline criado (id/hash), configuração
  lida de volta e path estável confirmado. `irrigacao-resumo` removido por ser
  redundante. Verificação visual indisponível (screenshot mode desabilitado);
  a renderização da strategy no navegador e os botões ainda não foram testados
  visualmente.
- 2026-11-27: comando MQTT retido em `terrasmart/command` limpo (payload
  vazio, `retain: true`); OFF `[{"id":102,"data":0},{"id":101,"data":0}]`
  publicado com QoS 1 e `status_setor_b` confirmou `off` às 22:22.
- 2026-11-27: `irrigar_setor_a`, `irrigar_setor_b` e
  `emergencia_erro_na_irrigacao` atualizados para desligar A/B com até 5
  tentativas, QoS 1 e confirmação; emergência não força `ocioso` sem
  confirmação. Teste real de ciclo pendente.
- 2026-11-27: criada `automation.irrigacao_rede_de_seguranca` (unique_id
  1795829639217) com auto-off após 2 min e verificação no boot; removida
  `automation.irrigacao_sequencia_setores` (duplicava a sequência e usava
  payloads inválidos). Teste funcional da rede de segurança pendente.
- 2026-11-27: `overview-personalizado` definido como dashboard principal do
  sistema (`default_panel` no frontend system data); usuário conectado sem
  override pessoal. Verificação visual no navegador ainda pendente.
- 2026-11-30: criado `input_number.tempo_de_enchimento_manual` (1–30 min,
  padrão 14, slider); `automation.irrigacao_manual_botoes` passou a usar o
  valor no `delay` e nas notificações (hash `9de9afc4899ea633`); adicionado
  tile de ajuste e atualizadas as confirmações nos dois dashboards. Template
  do delay renderizou 840 s com o padrão 14 e 600 s ao ajustar o helper para
  10; valor restaurado para 14. Ciclo real com tempo alterado ainda pendente.
- 2026-12-01: helper ampliado para 0–30 min e `automation.irrigacao_manual_botoes`
  reestruturada (hash `41a921ecb1609f1c`): com 0 min, não muda para
  `enchendo_reservatorio`, não liga a bomba do poço e inicia setor A/B/completo
  direto. A disponibilidade da bomba do poço só é exigida quando há enchimento,
  e os setores A/B passaram a desligá-la apenas quando não está
  indisponível (hashes `c9c7ea09176b5638` e `4de23033883f3093`). Validado
  `numeric_state above 0` = false em 0, delay 0 s, e 14 min continua 840 s; tile
  renomeado para "0 = pular" nos dois dashboards. Teste real com 0 min
  pendente.
- 2026-12-01: criado `input_number.tempo_de_recuperacao_do_reservatorio`
  (0–30 min, padrão 5, slider) e atualizada
  `automation.recupera_nivel_reservatorio` (hash `8799100f0337ec30`): com >0,
  espera o tempo escolhido e desliga a bomba do poço ao final (se ligada); com
  0, desliga a bomba se estiver `on` e inicia B direto. O desligamento agora só
  ocorre quando `switch.bomba_poco_switch` está `on`, evitando falha com entidade
  indisponível. Templates validados: `above 0` true em 5 min, false em 0;
  delay 300 s e 0 s; helper restaurado para 5. Dashboards `irrigacao-painel`
  (hash `5bb07bd20d67cd5c`) e recurso inline (hash
  `a6f0f33ac60ac98597d6dfdb93d2e2f4679155e3ed2ec6ed0196a23a50f7c73b`,
  5.397 bytes) atualizados com o tile "Tempo de recuperação (0 = imediato)".
  `config_check` válido. Teste real pendente.
- 2026-12-01: `overview-personalizado` simplificado para a strategy built-in
  `home-overview` (hash `2b331b3681f1d839`), com favoritos apenas de status
  (cerca elétrica + irrigação), `hide_suggested_entities: true` e
  `hide_welcome_message: true`; recurso customizado
  `home-overview-irrigation` removido (id antigo
  `2d4fd533eaf74e31b7acbfd9f0d12745`). O overview volta a gerar resumos,
  clima e áreas; controles de tempo e botões ficam somente no
  `irrigacao-painel`. Verificação visual pendente.
- 2026-12-01: criado `script.cancelar_irrigacao` (alias "Irrigação -
  cancelar", `mode: single`, `max_exceeded: silent`, hash
  `082ced4ef1108d15`), que interrompe as
  automações de ciclo com `automation.turn_off`/`stop_actions: true`,
  religa as que estavam `on`, desliga bombas e envia OFF A/B com retry.
  Confirmado na fonte do HA 2026.11.3 que `DEFAULT_STOP_ACTIONS = True` e
  que `automation.turn_off` interrompe a execução em curso (a nota anterior
  neste documento estava incorreta).
- 2026-12-01: teste a seco do `script.cancelar_irrigacao` com sistema
  `ocioso` e bombas/válvulas OFF: script terminou (`finished`), as seis
  automações de ciclo voltaram a `on`, estado permaneceu `ocioso`, bombas e
  status A/B `off`; logbook "Irrigação cancelada". Botão "Cancelar
  irrigação" adicionado ao `irrigacao-painel` (hash
  `b7a39895d38699eb`). Teste durante ciclo real e caminho de falha
  pendentes.
- 2026-12-01: cancelamento com `automation.irrigar_setor_b` desabilitada:
  o script manteve B `off` e religou as demais; B foi reabilitada em seguida
  e as seis automações de ciclo ficaram `on`.
- Pendente: ciclo real de enchimento + setor A/B/ciclo completo.

## Como alterar com segurança

1. Leia este documento e confira o estado atual no HA.
2. Nunca altere durante um ciclo em andamento; espere `ocioso`.
3. Preserve as opções existentes do `input_select` e os `unique_id` das
   automações.
4. Mudanças em `irrigar_setor_a`/`irrigar_setor_b` e
   `recupera_nivel_reservatorio` afetam também o ciclo agendado; teste os dois
   fluxos.
5. Atualize este documento e o `AGENTS.md` se criar novas entidades, estados ou
   riscos.
6. Os botões são `input_button`; o serviço correto é `input_button.press`
   (usado no dashboard). A automação manual dispara por mudança de estado dos
   `input_button` (ignora transições de/para `unavailable`), não pelo gatilho
   `button.pressed`.
7. O Overview novo é built-in e não aceita views/cards. O
   `overview-personalizado` usa a strategy built-in `home-overview`
   diretamente; para mudar os status exibidos, edite `favorite_entities` e
   mantenha apenas status (controles de tempo/botões ficam no
   `irrigacao-painel`).
8. Preserve `script.cancelar_irrigacao` e o botão "Cancelar irrigação".
   Mantenha `automation.turn_off` com `stop_actions: true`; não substitua por
   um serviço que não pare a execução em curso.
