# Arquitetura de descoberta e mesh ESP-NOW TerraSmart

## 1. Objetivo e escopo

Este documento detalha um plano para que os dispositivos TerraSmart descubram
automaticamente gateways ESP-NOW e, quando não houver alcance direto, possam
encaminhar mensagens por outros dispositivos até um gateway.

Objetivos:

- eliminar a dependência de `GTWY_MAC` fixo nos nodes;
- escolher o gateway direto com melhor sinal quando houver mais de um
  disponível;
- estender a cobertura por meio de nós roteadores sempre ligados;
- recuperar rotas após reinício, perda de sinal ou indisponibilidade de um
  gateway/roteador;
- manter cada leitura associada ao node de origem até o MQTT/Home Assistant;
- evitar loops, duplicatas, mudanças excessivas de rota e entrada de dispositivos
  não autorizados.

Este plano é para uma malha TerraSmart implementada sobre ESP-NOW. ESP-NOW não
fornece mesh nem retransmissão automática: descoberta, encaminhamento, controle
de duplicatas e recuperação de rota serão responsabilidade do protocolo da
aplicação.

## Premissas de hardware acordadas

O plano de implementação assume a seguinte composição:

- gateways de rádio ESP-NOW: ESP32;
- gateway Wi-Fi/MQTT: ESP32 dedicado, separado do gateway de rádio;
- nodes sensores/folhas: Wemos D1 mini baseado em ESP8266;
- primeiro roteador mesh de teste: ESP32 dedicado e sempre ligado.

O gateway MQTT é um equipamento separado do gateway ESP-NOW. A comunicação
entre os dois continuará pelo link de integração já usado/configurado no
firmware (atualmente UART para a topologia com gateway ESP32). Após dificuldades
com as placas D1 mini na bancada, o front-end MQTT passa a usar outro ESP32.
Os ambientes antigos de ESP8266 permanecem disponíveis para compatibilidade.

Os Wemos D1 mini sensores serão folhas na primeira versão, mesmo quando
alimentados continuamente. Assim, a validação do roteamento não depende de
compartilhar o papel de sensor e roteador. Um ESP32 dedicado fará o papel de
roteador nos testes de um salto e múltiplos saltos. Um sensor D1 mini só poderá
ser promovido a roteador em uma fase futura, mediante configuração explícita,
alimentação contínua e validação de memória/peers.

Todos os dispositivos usarão um canal ESP-NOW comum no MVP (canal 1). Mudança
de canal, busca por vários canais e roteamento multicanal ficam fora do MVP.

## 2. Estado atual do projeto

O projeto usa a biblioteca Farm Data Relay System (FDRS), fixada no commit
`33fca6e8c3bd8f8fe5c0dac4c04648c80c6a7723`. No fluxo atual:

- o endereço do gateway é formado estaticamente a partir de `GTWY_MAC`;
- `beginFDRS()` inicializa o ESP-NOW e cadastra esse endereço como peer;
- `addFDRS()` registra um controller em um gateway conhecido;
- o gateway mantém peers e encaminha leituras recebidas;
- não há descoberta de gateways, troca dinâmica de endereço/canal nem
  encaminhamento mesh de node para node;
- leituras FDRS contêm `id`, `t` e `d`, sem um identificador global obrigatório
  do node de origem.

A configuração atual do node define `GTWY_MAC 0x01` e canal 1. A arquitetura
de descoberta não pode ser habilitada apenas mudando essa configuração: será
necessário adicionar um protocolo e adaptar a integração com FDRS. As alterações
na biblioteca devem ser mantidas em um fork controlado ou em patches de build
versionados e cobertos por verificações.

## 3. Papéis dos dispositivos

### 3.1 Gateway ESP-NOW

É a saída da mesh para UART/MQTT/Home Assistant. Deve:

- possuir identidade lógica estável e única;
- anunciar sua presença, rede, canal, versão e capacidade;
- aceitar registros autenticados;
- receber mensagens locais ou encaminhadas;
- reconhecer a origem original da leitura;
- entregar dados ao backend e encaminhar comandos para a mesh;
- continuar atendendo os dispositivos locais durante falhas do MQTT, quando
  possível.

### 3.2 Nó roteador

É um ESP8266/ESP32 alimentado continuamente, com rádio disponível para receber
e retransmitir tráfego. Deve:

- anunciar ou propagar caminhos válidos até gateways;
- encaminhar mensagens de outros nodes;
- confirmar recebimento por salto, manter uma fila limitada e descartar
  duplicatas;
- deixar de anunciar uma rota quando o próximo salto expirar.

Um dispositivo em deep sleep não pode oferecer encaminhamento enquanto dorme.
Por isso, a primeira versão deve permitir roteamento apenas em dispositivos
sempre ligados. Nodes de bateria/deep sleep serão dispositivos folha.

### 3.3 Nó folha/sensor

Produz leituras e comandos de estado. Pode enviar diretamente para um gateway
ou usar um roteador descoberto. Não encaminha mensagens de terceiros na primeira
versão.

### 3.4 Gateway MQTT

Continua sendo o front-end de Wi-Fi/MQTT. Não participa diretamente do rádio
ESP-NOW, salvo se uma placa/firmware combinar explicitamente os dois papéis.
Gateways ESP-NOW encaminham os dados ao gateway MQTT pelo link já adotado no
projeto (por exemplo, UART).

## 4. Topologia e identidade

Exemplo de topologia:

```text
Sensor A ----------- Gateway ESP-NOW 01 ---- UART/MQTT ---- Home Assistant
    \
     Roteador ESP-NOW -------- Gateway ESP-NOW 02 ---- UART/MQTT ----/
           /
Sensor B
```

Cada dispositivo deve ter:

- um identificador de rede lógico, estável e diferente de um segredo;
- um ID de dispositivo globalmente único dentro dessa rede;
- o MAC de rádio real para endereçamento ESP-NOW e diagnóstico;
- um papel: gateway, roteador ou folha;
- uma versão do protocolo.

O `MAC_PREFIX` atual (`AA:BB:CC:DD:EE`) e o último byte configurado em
`UNIT_MAC`/`GTWY_MAC` não são suficientes para uma identidade global segura. O
prefixo é fixo na biblioteca; IDs lógicos duplicados causam ambiguidades mesmo
quando os MACs de rádio são diferentes. Um gateway deve ter ID persistente e
único, nunca gerado aleatoriamente em cada boot. O cadastro e a atribuição desses
IDs precisam ser definidos antes de instalar vários dispositivos.

O identificador do node precisa acompanhar os dados por todos os saltos. O
gateway MQTT não deve inferir a origem somente pelo gateway que recebeu o
pacote: diferentes nodes podem compartilhar um gateway e gateways redundantes
podem receber dados de uma mesma área.

## 5. Canal de rádio

ESP-NOW opera no canal atual do rádio. Um dispositivo só escuta um canal por
vez; portanto, um nó não descobre simultaneamente anúncios em canais diferentes.

### Recomendação para a primeira versão

- usar um canal comum em toda a mesh (canal 1 inicialmente, conforme o projeto);
- validar que todos os gateways e roteadores permanecem nesse canal;
- não fazer varredura de canal durante tráfego normal;
- registrar o canal como parte dos anúncios e da configuração persistida.

Usar canais diferentes pode reduzir interferência em redes planejadas, mas um
rádio único não consegue receber e retransmitir continuamente em dois canais.
Para suportar canais diferentes será preciso definir janelas de varredura,
reconexão e perda temporária de tráfego, ou usar hardware dedicado por canal.
Isso fica fora do MVP.

## 6. Descoberta e anúncios

### 6.1 Anúncio do gateway

O gateway transmite periodicamente um anúncio broadcast. O intervalo inicial
deve ser configurável; como ponto de partida para testes, usar 1–3 segundos
durante provisionamento e 10–30 segundos em operação estável. O anúncio deve
conter:

- tipo e versão da mensagem;
- ID da rede;
- ID lógico e MAC de rádio do gateway;
- canal;
- nonce/contador monotônico do gateway;
- estado/capacidade, se for possível medi-los de forma confiável;
- parâmetros de autenticação adequados à decisão de segurança.

O broadcast serve para descoberta, não deve conceder por si só acesso
permanente.

### 6.2 Descoberta pelo node

No primeiro provisionamento, o node:

1. inicializa no canal conhecido da instalação;
2. escuta anúncios por uma janela definida, com pequenas variações aleatórias
   para reduzir respostas sincronizadas;
3. valida rede, versão, identidade e autenticação;
4. coleta várias medições por candidato, não apenas um pacote;
5. tenta confirmação unicast com o candidato selecionado;
6. persiste a seleção somente após a confirmação.

O node guarda uma tabela limitada de candidatos com ID, MAC, canal, RSSI das
amostras, horário da última mensagem e resultado de confirmação. Entradas
expiram para evitar usar anúncios antigos.

### 6.3 Nós roteadores e anúncios de rota

Um roteador precisa anunciar que alcança um ou mais gateways. Para o MVP,
preferir um protocolo de vetor de distância simplificado, em que cada anúncio
de rota informe:

- ID do gateway de destino;
- ID do próximo salto;
- sequência/época originada pelo gateway, para distinguir informação nova;
- número de saltos;
- custo/qualidade acumulada ou estimada;
- tempo de validade;
- identidade e autenticação do anunciante.

O receptor não aceita uma rota anunciada por si mesmo como próximo salto, nem
rotas que excedam o limite de saltos. Sequência mais nova prevalece; para a
mesma sequência, comparar custo e desempatar deterministicamente pelo ID do
próximo salto. Rotas deixam de ser válidas após timeout sem atualização.

Gateways e roteadores não devem retransmitir anúncios sem limite. Usar
intervalo, jitter, supressão de anúncios equivalentes e validade finita.

## 7. Seleção de gateway e rota

### 7.1 Acesso direto

Quando vários gateways compatíveis forem ouvidos diretamente pelo node, a
preferência definida para o TerraSmart é escolher o gateway com sinal recebido
mais forte. O RSSI deve ser amostrado repetidamente e filtrado (por exemplo,
mediana ou média móvel) para reduzir variações instantâneas.

RSSI mais alto significa sinal mais forte (por exemplo, -55 dBm é mais forte
que -75 dBm). A leitura de RSSI é do pacote recebido pelo próprio dispositivo;
não se deve presumir que o gateway consegue informar com precisão o RSSI de
outros enlaces.

A disponibilidade da medição de RSSI deve ser confirmada para cada combinação
de ESP8266/ESP32 e versão do core Arduino. Se uma plataforma não expuser RSSI de
recepção confiável no callback utilizado, a seleção precisará usar sucesso e
tempo de ACK como aproximação, ou exigir uma API de rádio adequada.

### 7.2 Mesh

Em uma rota com vários saltos, o RSSI do primeiro enlace não revela a força do
sinal do gateway remoto. A rota deve ser escolhida com uma métrica de caminho:

- eliminar caminhos inválidos/expirados;
- preferir menor número de saltos como critério de simplicidade inicial;
- entre rotas equivalentes, preferir melhor qualidade observada dos enlaces;
- considerar falhas e atraso de confirmação;
- desempatar por ID estável.

O objetivo de selecionar o gateway mais forte aplica-se diretamente quando há
gateway visível. Via mesh, a decisão possível é selecionar o melhor caminho
estimado até um gateway, que pode não ser o gateway cujo sinal direto seria
mais forte em outra posição.

### 7.3 Histerese e estabilidade

Reavaliar candidatos periodicamente, mas não trocar a cada flutuação. Uma troca
só deve ocorrer quando:

- a rota atual falhar um número configurável de confirmações; ou
- outra rota/gateway superar de forma consistente um limiar de melhoria durante
  várias medições;
- tiver passado um intervalo mínimo desde a última troca, exceto em falha real.

Os valores exatos do limiar, quantidade de amostras e intervalo mínimo devem
ser medidos no local e permanecer configuráveis. Nunca persistir uma nova rota
antes de confirmar comunicação nela.

## 8. Formato e encaminhamento de dados

As leituras FDRS atuais não carregam identidade global do node nem campos de
roteamento. A camada mesh deve encapsular os dados FDRS em um envelope próprio,
sem alterar o significado de `id`, `t` e `d`.

Campos mínimos do envelope de dados:

- versão e tipo da mensagem;
- ID da rede;
- ID de origem e ID de destino/gateway;
- contador de sequência por origem;
- número de saltos restantes (TTL);
- quantidade/tamanho e payload FDRS;
- autenticação/integridade, quando definida.

Fluxo de encaminhamento:

1. O node cria uma mensagem com origem, sequência e TTL inicial.
2. Envia ao próximo salto da rota selecionada.
3. O próximo salto valida rede, integridade, TTL e duplicata.
4. Se for gateway de destino, entrega a leitura ao adaptador FDRS/MQTT.
5. Caso contrário, reduz TTL e encaminha ao próximo salto da própria tabela.
6. Cada salto confirma recepção; o originador repete em timeout de forma
   limitada e com atraso crescente.
7. Mensagens sem rota, expiradas ou repetidas são descartadas e contabilizadas.

A chave de deduplicação deve combinar pelo menos ID de origem e sequência. A
tabela de duplicatas deve ter limite de memória e expiração. TTL/hop-limit,
limite de tentativas e fila de envio devem ser finitos para evitar loops e
consumo ilimitado de memória.

Para comandos no sentido inverso, o envelope preserva o ID do node de destino e
o gateway usa a tabela de rotas para encaminhá-lo. O nó folha confirma o
comando; a confirmação também percorre o caminho de retorno ou uma rota válida
até o gateway.

## 9. Confiabilidade e recuperação

### Falha de um salto

- aguardar ACK por salto;
- repetir poucas vezes com backoff;
- marcar enlace degradado após falhas consecutivas;
- invalidar a rota e consultar alternativa;
- evitar bloquear o loop principal enquanto aguarda ACK.

### Perda de gateway

- gateways anunciam presença e rotas com timeout;
- rotas desatualizadas expiram;
- o nó escolhe outro gateway direto ou um caminho via roteador;
- persistir a nova rota apenas após confirmação ponta a ponta ou confirmação
  definida pelo protocolo.

### Reinício

O node persiste a última rota confirmada, mas usa isso como preferência de
arranque, não como verdade eterna. Ao iniciar, testa essa rota por tentativas
limitadas; sem resposta, inicia descoberta completa. Gateways reconstroem estado
de vizinhos e rotas a partir dos anúncios após reboot; não dependem de uma lista
de peers volátil para sempre.

### Filas e perda temporária do backend

Decidir quais mensagens podem ser armazenadas e por quanto tempo. Para a
primeira versão, preferir fila pequena em RAM e descarte explícito de leituras
antigas, em vez de gravar cada retransmissão em flash. Comandos de controle
podem precisar de política de prioridade e expiração diferente de telemetria.

## 10. Identidade de leituras e integração MQTT/Home Assistant

O encaminhamento não pode descartar a origem. O gateway deve exportar ao
backend um identificador de node além do ID do sensor, por exemplo:

```json
{
  "node_id": "node-002A",
  "gateway_id": "gw-01",
  "reading_id": 2,
  "type": 1,
  "data": 23.4,
  "sequence": 1042,
  "hops": 2
}
```

O formato acima é ilustrativo; a compatibilidade com a estrutura JSON FDRS
existente deve ser preservada ou versionada. O Home Assistant precisa conseguir
criar entidades estáveis por `node_id` e sensor, e distinguir:

- último dado recebido;
- disponibilidade do node;
- qualidade/rota usada, se exposta;
- disponibilidade do gateway MQTT, que é diferente da disponibilidade de cada
  node.

Disponibilidade de um node deve ser inferida no backend a partir do horário da
última mensagem ou de um heartbeat do próprio node. Um heartbeat do gateway
MQTT não prova que os sensores ESP-NOW estão ativos. Nodes silenciosos ou em
deep sleep exigem timeout maior que o intervalo normal entre transmissões.

## 11. Segurança e provisionamento

Antes de instalação em campo, definir:

- identificador da rede e segredo/chave com entropia adequada;
- como o segredo é inserido no gateway e nos nodes;
- janela de pareamento, botão físico ou autorização central para novos nodes;
- autenticação de anúncios, pedidos de rota, dados e comandos;
- criptografia ESP-NOW e gerenciamento de chaves suportados em cada plataforma;
- revogação de node perdido e rotação de credenciais;
- comportamento de recovery se as credenciais forem apagadas.

Um broadcast de descoberta não pode autorizar sozinho um dispositivo. Validar
todos os comprimentos/campos recebidos antes de copiar/processar dados, limitar
taxas e rejeitar origem, sequência, versão ou TTL inválidos.

## 12. Limites de recursos e comportamento de roteadores

ESP8266 tem memória e número máximo de peers mais limitados que ESP32. Antes da
implementação, medir limites reais da versão do core e da API ESP-NOW do projeto.
O protocolo deve limitar:

- tamanho da tabela de vizinhos e rotas;
- tamanho da tabela de deduplicação;
- quantidade e tamanho das mensagens em fila;
- número de saltos;
- peers cadastrados simultaneamente;
- taxa de anúncios e retransmissões.

Nodes roteadores são pontos de falha e consomem energia e tempo de rádio. Eles
devem anunciar capacidade/carga apenas se houver métrica útil e confiável; uma
indicação falsa de carga pode piorar a seleção. Uma primeira versão deve manter
roteadores fixos/sempre ligados e sem deep sleep.

## 13. Plano de implementação por fases

Cada fase deve gerar uma alteração pequena, um firmware compilável e um teste
reproduzível antes de iniciar a fase seguinte. Não ativar simultaneamente
descoberta, roteamento mesh e alteração de payload MQTT: testar cada camada
separadamente facilita isolar falhas. A subseção 13.1 organiza o trabalho como
uma sequência de PRs para revisão e entrega incremental. A descoberta direta
entre node e gateway é o objetivo inicial; mesh fica fora do caminho crítico da
migração.

### 13.1 Decomposição em pull requests

As fases abaixo são marcos técnicos; não devem ser executadas todas em uma única
PR. A sequência seguinte divide o trabalho em alterações revisáveis e testáveis.
Cada PR deve ter escopo próprio, firmware/build reproduzível e critério de
aceitação. Uma PR pode ajustar o plano após evidência de bancada, mas não deve
acumular a etapa seguinte.

#### PR 1 — baseline reproduzível e contrato de compatibilidade

- Seguir [production-baseline.md](production-baseline.md) para registrar builds,
  versões, topologia, payloads, tópicos, comandos, boards e resultados do teste
  ponta a ponta.
- Manter evidências de compilação separadas das evidências de bancada; build
  aprovado não comprova comunicação física.
- Não alterar o protocolo nem os firmwares instalados.

**Aceitação:** todos os ambientes de produção compilam ou têm falhas conhecidas
documentadas; o caminho sensor → ESP-NOW → UART → MQTT é registrado em bancada;
os contratos legados conhecidos estão documentados e nenhum segredo foi incluído.

**Contrato de comando após PR 8:** mensagens FDRS de controle usam o tópico
individual `terrasmart/gateways/<MAC>/command`, visível no portal/status. O tópico
legado `terrasmart/command` é aceito temporariamente para compatibilidade; ele é
compartilhado e pode atingir qualquer gateway que ainda o assine. Migre os
produtores de comando para os tópicos individuais antes de retirar essa
assinatura legada.

#### PR 2 — eliminar colisões entre gateways MQTT

- Derivar um client ID MQTT único e estável da identidade de fábrica de cada
  gateway MQTT.
- Publicar o status em um tópico próprio por gateway, preservando o tópico de
  dados e seu payload atuais.
- Configurar Last Will por gateway e limpar o status retido legado no primeiro
  contato da versão nova com o broker.
- Validar dois gateways MQTT conectados simultaneamente ao mesmo broker.

**Aceitação:** os gateways permanecem conectados ao broker ao mesmo tempo, cada
um mantém seu status independente e o consumidor atual de dados continua
recebendo o formato legado; a queda de cada gateway atualiza somente seu próprio
Last Will/status.

#### PR 3 — definir identidade automática e envelope versionado

- Especificar a identidade estável derivada da MAC de fábrica, separada dos IDs
  semânticos de sensores e das credenciais de segurança.
- Definir o envelope ESP-NOW e os campos de origem, gateway, sequência, versão e
  limite de tamanho.
- Definir o payload MQTT versionado para o broker compartilhado. O tópico de
  dados pode continuar comum, mas cada mensagem nova deve identificar `node_id`
  e `gateway_id`; o status permanece por gateway.
- Definir como comandos e atualizações OTA identificam o gateway/dispositivo
  alvo, para que gateways no mesmo broker não executem comandos alheios.
- Nesta PR, registrar contratos e exemplos; não ativar o novo formato em
  produção.

Contrato definido nesta etapa para orientar a implementação: [multi-gateway-protocol-v1.md](multi-gateway-protocol-v1.md).
Ele distingue o `gateway_id` do front-end MQTT do `radio_gateway_id` do ESP32,
mantém o tópico/payload legado e reserva `terrasmart/data/v1` para objetos
versionados. Segurança criptográfica, provisionamento de `network_id` e alvo OTA
individual por `node_id` continuam requisitos antes das respectivas fases de
ativação.

**Aceitação:** formatos, transição legado/novo, IDs e roteamento de comandos
estão especificados antes de alterar o tráfego dos dispositivos.

#### PR 4 — prova isolada de identidade e descoberta no rádio

- Criar ou estender firmware de diagnóstico para dois gateways ESP32 com
  identidade estável derivada da MAC de fábrica e anúncios versionados.
- Verificar recepção nos modelos de node em uso, canal e limites de peers.
- Medir o que os cores realmente oferecem para a qualidade de enlace; não
  assumir RSSI quando a API não o fornece.
- Manter os ambientes de produção intocados.

**Aceitação:** dois gateways são distinguidos após reinicializações e a
compatibilidade de rádio está demonstrada nos hardwares de produção.

#### PR 5 — descoberta experimental, sem persistência

- Implementar descoberta e resposta unicast em um ambiente de build
  experimental, inicialmente sem substituir o caminho fixo de produção.
- O node coleta candidatos, ignora versões/redes incompatíveis e seleciona um
  gateway usando a métrica de enlace validada na PR 4.
- Ainda não encaminhar leituras de produção nem gravar a associação em flash.

**Aceitação:** com dois gateways visíveis, o node seleciona e confirma um deles
repetidamente sem alternância instável; o firmware legado continua disponível.

#### PR 6 — associação persistente e recuperação direta

- Persistir a última associação confirmada em formato versionado e validado.
- Testar arranque em ordens diferentes, perda do gateway e redescoberta de outro
  gateway compatível.
- Limitar tentativas e escritas em flash; manter fallback para descoberta.

**Aceitação:** reinicialização ou perda do gateway não exige reconfiguração
manual e uma associação inválida não impede nova descoberta.

Implementação experimental desta etapa: `espnow_discovery_node.cpp` grava a
associação somente depois de três respostas unicast consecutivas. O registro
contém magic, versão, `network_id`, canal, MAC STA ativa do gateway e CRC-32;
comprimento, endereço unicast, checksum, rede e canal são validados no boot.
ESP32 usa NVS (`Preferences`); D1 mini usa a região EEPROM emulada. Após reboot,
o candidato persistido é sondado primeiro e continua sujeito a beacon recente e
confirmação da aplicação. Com três falhas ou expiração do beacon, a preferência
em RAM é invalidada e a descoberta geral retoma. A migração v1/vazio/corrompido
falha aberta para descoberta. Gravação só ocorre quando muda o MAC confirmado,
evitando writes por beacon; a associação não é credencial nem configuração de
produção.

Testes unitários do registro: `pio test -c platformio-native.ini -e native -f
test_discovery_association`. O build de D1 mini reserva 1 MB para EEPROM
emulada (`eagle.flash.4m1m.ld`); a área usada é o começo da partição EEPROM e
não grava de novo se a associação confirmada não mudar.

**Bancada de associação persistente, 05/11/2026:** com o D1 mini
`EC:FA:BC:D4:E7:33` em `ttyUSB3`, o node selecionou o gateway
`AA:BB:CC:DD:EE:02`, exibiu `Confirmed association saved` e, após reset, carregou
`Loaded persisted gateway preference: AA:BB:CC:DD:EE:02`, reconfirmando-o em
quatro respostas correspondentes no primeiro relatório. Mantendo o gateway 02
em reset, o node invalidou a preferência após falhas, confirmou o gateway 01
(`AA:BB:CC:DD:EE:01`) e salvou a nova associação. Um segundo reboot carregou a
preferência 01 e a confirmou em quatro sondagens. Não foram observados timeouts
para o gateway disponível nem descartes de fila. Os gateways e o node estavam
em firmwares experimentais; nenhum tráfego de produção foi alterado.

#### PR 7a — piloto isolado do envelope de dados ESP-NOW

- Implementar o codec binário do [contrato v1](multi-gateway-protocol-v1.md),
  com serialização explícita e validação de rede, destino, versão e comprimento.
- Usar ambientes de bancada independentes para um node D1 mini e um gateway
  ESP32. O node gera uma leitura FDRS sintética; o gateway decodifica e imprime
  identidade, boot, sequência e leitura, sem inicializar FDRS de produção.
- Manter endereçamento fixo ao MAC STA de fábrica do ESP32 de bancada. A
  associação dinâmica e o transporte de dados ainda não estão integrados.
- Testar bytes conhecidos, rejeição de quadros inválidos, identidade e sequência
  no rádio, incluindo reboot do node e mudança de `boot_id`.

**Aceitação desta subetapa:** builds ESP8266/ESP32 e testes do codec aprovados;
gateway piloto recebe o conteúdo e os identificadores esperados pela serial.
Não é uma prova sensor → MQTT nem uma ativação dos firmwares de produção.

#### PR 7b — ponte UART/MQTT versionada do piloto

**Objetivo:** transportar uma leitura v1 recebida pelo ESP32 até o tópico
`terrasmart/data/v1`, preservando a origem e o contrato legado.

1. Definir o framing UART v1 antes de implementar: delimitação, tamanho máximo,
   versão, CRC, timeout, ressincronização e comportamento diante de bytes
   parciais, quadros OTA e dados legados. Não assumir que o parser JSON UART
   existente reconhece o novo formato.
2. No gateway ESP32 piloto, enfileirar uma representação validada da leitura
   com `source_mac`, MAC de fábrica do gateway de rádio, `boot_id`, `sequence`
   e campos FDRS; limitar memória e contabilizar descarte por fila cheia.
3. No gateway MQTT D1 mini, identificar seu próprio `gateway_id`, validar o
   framing e publicar um objeto v1 por leitura conforme o contrato. A associação
   do ESP32 ao front-end MQTT deve ser configurada no par. Não inferir origem
   a partir do gateway MQTT. Usar `hops: 0` no enlace direto.
4. Manter `terrasmart/data` como array legado; se houver dupla publicação,
   usar apenas o formato legado nesse tópico e o objeto no tópico `/v1`.
   Definir explicitamente deduplicação por `node_id + boot_id + sequence`,
   filas, limites e política quando UART ou broker estiverem indisponíveis.
5. Testar parser com quadros truncados, CRC incorreto, versões desconhecidas,
   excesso de comprimento, fragmentação, sequência duplicada e coexistência OTA;
   em bancada, confirmar origem, sequência, valores e tópicos no broker e testar
   reinício/desconexão sem afetar clientes legados.

**Aceitação da PR 7b:** a mesma leitura do piloto chega ao broker com
`node_id`, `gateway_id`, `radio_gateway_id`, `boot_id`, sequência e dados
corretos; o payload legado e os canais de comando/OTA existentes permanecem
compatíveis. Autenticação/provisionamento e validação do D1 intermitente seguem
pendentes antes de qualquer migração para produção.

**Protótipo isolado PR 7b:** o framing UART usa linha ASCII fixa de 100 bytes:
`!TS1:` + 86 caracteres hexadecimais maiúsculos representando 43 bytes
(`radio_gateway_mac[6]` + envelope ESP-NOW de 37 bytes) + CRC-32 IEEE de oito
caracteres hexadecimais sobre os 43 bytes + `\n`. O parser limita o tamanho,
expira fragmentos após um segundo e se ressincroniza ao receber `!`. Linhas
estranhas, tamanho ou CRC inválido não são entregues. Este parser opera em UART
dedicada ao piloto: reconhecer uma linha OTA como inválida **não** demonstra
coexistência com o parser FDRS/OTA de produção.

O ESP32 `esp32dev_data_uart_pilot` usa TX GPIO17 e RX GPIO16 a 9600 baud; o
front-end `d1_mini_uart_mqtt_pilot` usa RX D6/GPIO12 e TX D7/GPIO13 por
SoftwareSerial. Conectar TX→RX, RX→TX e GND comum para o teste físico. A ponte
verifica o MAC de rádio configurado, rede e destino; mantém fila RAM de sete
leituras (descarta novas quando cheia) e cache de 16 mensagens já publicadas,
identificadas por origem, boot e sequência. Não há persistência da fila/cache,
ACK UART de aplicação ou confirmação de entrega MQTT além do resultado QoS 0
do cliente. O piloto publica somente `/v1`, rejeita valores não finitos e não
implementa o caminho legado. O OTA dos gateways pilotos foi adicionado depois;
os nodes pilotos ainda não têm OTA. Credenciais locais podem ser colocadas em
`include/terrasmart_pilot_secrets.h`, ignorado pelo Git, com `PILOT_WIFI_SSID`,
`PILOT_WIFI_PASSWORD`, `PILOT_MQTT_HOST`, `PILOT_MQTT_PORT`, `PILOT_MQTT_USER`
e `PILOT_MQTT_PASSWORD`. O build de teste USB pode usar os segredos locais já
existentes via `PILOT_USE_SHARED_SECRETS`, sem registrá-los nos logs.

A recepção UART do piloto ESP32 é executada em tarefa própria; no ESP8266, uma
função recorrente do scheduler atende a UART durante operações que cedem o
processador, e o cliente TCP atende a UART enquanto PubSubClient aguarda
CONNACK. Ambos usam o mesmo parser e fila, com exclusão mútua no ESP32. No
ESP8266, o atendimento cooperativo depende de chamadas a `yield()` ou da leitura
de disponibilidade TCP: períodos longos sem ceder ou interrupções bloqueadas
podem ainda causar perda; SoftwareSerial também está sujeito a limitações de
rádio e capacidade. A fila continua limitada a sete leituras, sem persistência
ou ACK UART; quando cheia, novas leituras são descartadas e contabilizadas.

**Bancada de reconexão ESP32:** com os três ESP32 e a UART física conectada, um
servidor de teste aceitou conexões TCP e reteve o CONNACK. Durante duas tentativas
de conexão, o gateway continuou recebendo, acumulou seis leituras, e reportou
zero quadros inválidos, rejeições, duplicatas e descartes. Após restaurar o
broker, a fila esvaziou; assinante independente recebeu 14 sequências
consecutivas 2992–3005. A configuração MQTT original foi restaurada. Os pilotos
ESP32 e ESP8266 compilaram, mas a situação de bloqueio e a UART SoftwareSerial
do ESP8266 ainda precisam ser testadas fisicamente.

**Front-end MQTT ESP32:** o ambiente `esp32dev_uart_mqtt_pilot` compila o mesmo
piloto para ESP32 e usa UART1 dedicada a 9600 baud (RX GPIO16, TX GPIO17). Para
a configuração privada de bancada já existente em `include/terrasmart_secrets.h`,
use `esp32dev_uart_mqtt_pilot_local`; o arquivo é ignorado pelo Git. Este
ambiente espera o gateway de rádio de MAC STA `D4:E9:F4:02:E5:EC`, configurado
em `pilot_uart_bench_identity`. Para outra placa, ajustar essa configuração no
node emissor, gateway de rádio e gateway MQTT antes da gravação.

O portal de configuração do piloto ESP32 e ESP8266 é compartilhado com os
gateways MQTT de produção em `src/terrasmart_mqtt_gateway_shared.inc`. A
persistência do piloto é isolada: NVS `ts-pilot` no ESP32 e offset 512 da EEPROM
emulada no ESP8266; produção mantém NVS `terrasmart` e offset 0. No ESP32, as
chaves do primeiro portal experimental são carregadas do mesmo namespace e
recebem o marcador `configured`. No ESP8266, o piloto anteriormente usava
credenciais de build, usadas como valores iniciais; o novo registro não altera
os primeiros 512 bytes de configuração de produção. Ambos os firmwares MQTT
ESP8266 carregam 1024 bytes antes de gravar, pois `EEPROM.commit()` apaga o
setor inteiro; assim cada um preserva o slot do outro. Firmwares antigos de
produção que carregam apenas 512 bytes podem apagar o slot do piloto ao salvar
ou redefinir; um registro já apagado precisa ser configurado novamente. O node
experimental de descoberta ESP8266 usa `EEPROM.begin(64)` e grava no início da
mesma EEPROM emulada, podendo sobrescrever esses registros ao trocar de firmware.
O piloto usa a página e o status comuns, mas não implementa comandos FDRS.
A etapa posterior de OTA local do front-end MQTT está descrita em
[ota.md](ota.md#ota-local-do-gateway-mqtt-piloto).

**Bancada do portal compartilhado:** no ESP32 `38:3E:51:D3:E3:74`, o AP
`TerraSmart-Setup-3E38` foi detectado; a página, `/api/status` e a varredura
`/api/networks` responderam. Salvar novamente os valores existentes retornou
HTTP 200 e Wi-Fi/MQTT reconectaram; após nova gravação, ambos apareceram
conectados. Não houve teste físico do portal compartilhado no ESP8266 nem do
enlace UART durante este ensaio. A abertura da porta serial produziu mensagens
de boot repetidas antes de estabilizar, sem causa identificada.

Ligação entre dois ESP32 do piloto (ambos com GND comum):

| Gateway de rádio ESP-NOW | Gateway MQTT |
| --- | --- |
| GPIO17 / TX | GPIO16 / RX |
| GPIO16 / RX | GPIO17 / TX |
| GND | GND |

```bash
pio run -c platformio-tests.ini -e esp32dev_data_uart_bench
pio run -c platformio-tests.ini -e esp32dev_uart_mqtt_pilot_local
pio test -c platformio-native.ini -e native -f test_uart_v1
```

Os dois ambientes ESP32 e os testes nativos de framing compilaram/passaram;
a comunicação física ESP32 ↔ ESP32 ainda requer gravação das placas e teste
em bancada. A UART do piloto é independente da UART de produção e não prova
compatibilidade FDRS/OTA. O ambiente de produção já existente para um ESP32
front-end MQTT é `esp32dev_mqtt_gateway`; ele é diferente deste piloto v1.

**Bancada parcial:** o ESP32 node (`ttyUSB2`, MAC `D4:E9:F4:02:E5:EC`)
enviou leitura sintética ao gateway ESP32 (`ttyUSB0`, MAC
`38:3E:51:D3:E3:74`); o computador retransmitiu os frames serializados entre os
USBs para o D1 MQTT (`ttyUSB3`, MAC `EC:FA:BC:D4:E7:33`). Um assinante
independente recebeu no broker 14/14 quadros encaminhados, sequências 111–124,
com `node_id=node-D4E9F402E5EC`, `gateway_id=gw-ECFABCD4E733`,
`radio_gateway_id=rgw-383E51D3E374`, `id=42`, `type=25`, `data=23.5`.
Este ensaio usa uma ponte USB do computador, não o fio UART GPIO. O piloto usa
um ESP32 como emissor sintético porque o único D1 conectado foi usado como
front-end MQTT; o caminho rádio D1 → ESP32 foi testado separadamente na PR 7a.
O teste físico UART, tolerância a desconexão, duplicatas em hardware, coexistência
FDRS/OTA e regressão do tópico legado permanecem pendentes: os critérios da PR
7b ainda não estão completos.

**Bancada com três ESP32 e UART física, 17/11/2026:** gateway MQTT
`38:3E:51:D3:E3:74` em `/dev/ttyUSB0`, gateway ESP-NOW
`D4:E9:F4:02:E5:EC` em `/dev/ttyUSB1` e node sintético
`B4:BF:E9:33:F4:98` em `/dev/ttyUSB2`. O node piloto fixo registrou
10 envios confirmados pelo enlace, zero falhas e zero erros de fila. O gateway
registrou as sequências 1–11, leituras `id=42`, `type=25`, `data=23.50`, e
no relatório `Accepted=10 rejected=0 queue_drops=0 uart_forwarded=10
uart_drops=0`. O contador `uart_forwarded` confirma somente escrita na UART
local, não recepção no outro ESP32. No mesmo intervalo o MQTT mostrou
`WiFi=1 MQTT=1`, mas `published=0`, `invalid=0` e `framing_rejected=0`;
um assinante independente conectou ao broker e não recebeu nenhuma mensagem
em `terrasmart/data/v1`. Portanto rádio e conexão MQTT foram verificados
separadamente, mas o enlace físico e o fluxo ponta a ponta não passaram.
Conferir GPIO17 do rádio → GPIO16 do MQTT e GND comum; a linha inversa usa
GPIO17 do MQTT → GPIO16 do rádio. A descoberta dinâmica é um experimento
separado e não está integrada a este piloto de dados de destino fixo.

Tentativa de teste separado de descoberta: a gravação do probe no gateway
ESP-NOW falhou antes da escrita, com ausência de resposta de sincronização do
bootloader; o firmware de dados permaneceu instalado e continuou recebendo.
Não há resultado de descoberta desta bancada.

**Continuação:** a continuidade dos fios cruzados TX/RX e do GND foi verificada
pelo usuário. Os firmwares configuram UART1 com GPIO16 RX, GPIO17 TX e
9600 8N1; a continuidade sozinha não identifica a causa da ausência de quadros.
Foi acrescentada contagem de bytes e marcadores no piloto MQTT para distinguir
ausência de sinal de dados parciais ou corrompidos. Os builds ESP32 e ESP8266
compilaram, mas a gravação no ESP32 MQTT com os fios ligados falhou no sync do
bootloader antes da escrita. O firmware anterior permanece em execução e
conectado. Repetir a gravação com os fios UART temporariamente desconectados e
reconectá-los para observar os novos contadores.

**Ligação corrigida e descoberta separada:** após mudar os fios para GPIO17→16
e GPIO16←17 nos dois ESP32, um assinante MQTT independente recebeu 10 leituras
consecutivas (sequências 2–11, `boot_id=3387080910`) em `terrasmart/data/v1`,
com node `B4:BF:E9:33:F4:98`, gateway MQTT `38:3E:51:D3:E3:74`, gateway rádio
`D4:E9:F4:02:E5:EC` e leitura `42/25/23.5`. O primeiro envio do node falhou
durante inicialização simultânea; os demais desse intervalo tiveram sucesso.
Outra execução mostrou os mesmos quadros nos logs dos gateways, sem rejeições
nem descartes, e MQTT conectado. É uma amostra curta, sem avaliação de alcance,
perda prolongada, comandos ou OTA.

Em teste separado, o gateway recebeu o probe experimental v2 (MAC ativa
`AA:BB:CC:DD:EE:01`); o node descobriu e confirmou esse endereço, com 25
sondagens e 25 respostas, zero timeouts e zero descartes relatados. Foi carregada
uma preferência já persistida, então não é prova de primeira associação limpa.
A descoberta ainda não está integrada ao piloto de dados: este envia ao MAC
fixo do gateway. Após o teste, ambos os firmwares de dados foram restaurados;
um assinante recebeu mais sete mensagens no broker. O upload do gateway gravou
e verificou os hashes, mas o PlatformIO reportou erro SCons ao finalizar; o
boot e as novas leituras confirmaram a execução da imagem restaurada.

**Tentativa de gravação do front-end D1 mini:** em 06/11/2026, foi conectado um
D1 mini em `/dev/ttyUSB0` (CP2102; MAC informado pelo ROM
`40:F5:20:1B:A9:FC`). O build `d1_mini_uart_mqtt_pilot_local` compila usando a
configuração local, mas o upload falha durante a gravação. O ROM informa
`boot mode:(3,4)` e entra em exceção; uma leitura `esptool flash_id` em 57600
baud reporta `Manufacturer: 00`, `Device: 0000`, flash size desconhecido e
falha de comunicação com o chip flash. Assim, ainda não é possível validar a
inicialização do firmware nesse D1. A tentativa ocorreu antes de ligar qualquer
fio UART aos ESP32. O upload do D1 e o teste integrado permanecem pendentes de
uma placa cuja flash possa ser identificada/programada.

**Bancada seguinte — identidade do gateway corrigida:** o ESP32 conectado
identificou-se pelo bootloader como `D4:E9:F4:02:E5:EC`, enquanto o firmware
anterior esperava `38:3E:51:D3:E3:74`; a verificação de MAC bloqueava sua
inicialização. O ambiente `esp32dev_data_uart_bench` usa a MAC real e imprime
separadamente a identidade esperada, a lida e erros de inicialização. Após
upload, inicializou o ESP-NOW. O D1 emissor de MAC `40:F5:20:03:92:89` foi
gravado com `d1_mini_data_v1_bench_node`: o ESP32 aceitou 20 leituras consecutivas
com `id=42`, `type=25`, `data=23.50`, sem descartes, e enfileirou 20 frames
UART. Os fios UART estavam desconectados e o D1 MQTT não estava ligado, portanto
isso não comprova entrega por fio nem publicação. O ambiente
`d1_mini_uart_mqtt_bench` foi compilado com a mesma MAC de gateway e os segredos
locais, mas ainda precisa ser gravado no D1 MQTT antes do teste físico.

**Bancada ponta a ponta com node D1 mini, 17/11/2026:** o D1 mini
`EC:FA:BC:D4:E7:33` em `/dev/ttyUSB2` foi gravado com
`d1_mini_data_v1_bench_node`; a gravação e o hash foram verificados. O gateway
de rádio `D4:E9:F4:02:E5:EC` em `/dev/ttyUSB1` e o gateway MQTT
`38:3E:51:D3:E3:74` em `/dev/ttyUSB0` executaram os pilotos existentes. Após
reinicialização simultânea ao abrir os monitores, a primeira transmissão do node
falhou; as sequências 2–13 foram aceitas e publicadas pelos gateways, com zero
rejeições e descartes nos relatórios. Um assinante MQTT independente recebeu
sequências consecutivas 36–43 em `terrasmart/data/v1`, com os três IDs esperados,
`boot_id=931718656`, `hops=0` e leitura sintética `42/25/23.5`. Este teste
confirma uma amostra curta de rádio, UART física e MQTT; não testa reconexão do
broker, coexistência com FDRS/OTA, descoberta dinâmica ou front-end MQTT ESP8266.

**Reconexão e reboot do node D1, 17/11/2026:** mantendo a mesma topologia,
somente o front-end MQTT piloto foi apontado temporariamente a um servidor TCP
de teste que aceitou duas conexões sem enviar CONNACK; o broker compartilhado
continuou disponível. Durante 12 segundos de indisponibilidade simulada, o
portal indicou Wi-Fi conectado e MQTT desconectado; os relatórios mostraram a
fila crescer de duas para quatro leituras, sem rejeições ou descartes. Após
restaurar a configuração original, o gateway reconectou, esvaziou a fila e
reportou `queued=0`, `invalid=0`, `framing_rejected=0`, `duplicate=0` e
`dropped=0`. Um assinante independente recebeu as sequências 128–143 sem
lacunas, inclusive as leituras 131–137 publicadas após a restauração. A primeira
tentativa de restaurar pelo portal expirou; uma segunda obteve sucesso e o
portal confirmou o endpoint original e MQTT conectado. O teste não reiniciou o
broker real nem verificou indisponibilidade prolongada ou fila cheia.

Em teste separado, a abertura da serial reiniciou o D1: o assinante recebeu
sequências 156–158 com `boot_id=931718656`, seguidas de sequências 1–5 com
`boot_id=479277074`, mantendo IDs e leitura esperados. Não foram testados aqui
reinícios isolados de cada gateway nem recuperação da fila RAM após reboot.

**Reinícios isolados dos gateways e fila cheia, 17/11/2026:** na mesma topologia,
a abertura da serial reiniciou cada gateway separadamente; em ambos os casos o
boot e a inicialização do piloto foram observados na respectiva serial. Um
assinante independente recebeu as sequências 95–103 ao reiniciar o gateway de
rádio e 104–112 ao reiniciar o gateway MQTT, sem lacunas nesses trechos e com
`boot_id=479277074`. Esta amostra não garante ausência de perda em todos os
instantes de reinicialização e não testa reboot com fila pendente.

Em outro ensaio, somente o gateway MQTT piloto foi apontado por 30 segundos ao
servidor TCP que aceita conexão mas não envia CONNACK; o broker real permaneceu
acessível. A fila atingiu sua capacidade de sete leituras, e o contador de
descartes chegou a nove após a reconexão. O assinante independente recebeu
sequências 119–128 e, após a fila esvaziar, 138–139: as leituras 129–137 foram
descartadas conforme a política de rejeitar novas leituras quando a fila enche.
O relatório final mostrou `queued=0`, `dropped=9` e zero quadros inválidos,
erros de framing ou duplicatas. A configuração original foi restaurada e o
portal confirmou Wi-Fi e MQTT conectados. O ensaio mostra perda esperada quando
a interrupção excede a capacidade da fila em RAM; não comprova persistência.

**Reboot do gateway MQTT com fila pendente, 17/11/2026:** com a mesma
topologia, o front-end piloto foi novamente apontado ao servidor TCP sem
CONNACK, mantendo o broker real disponível. O último relatório antes do reboot
indicou MQTT desconectado, quatro leituras em fila e zero descartes. Reabrir
sua serial reiniciou o ESP32; o boot e a inicialização do piloto foram
observados, e após o reboot a contagem de publicações voltou a zero. Mantendo o
endpoint de teste, novas leituras acumularam-se na fila. Depois de restaurar o
endpoint original, o gateway reconectou e esvaziou essa nova fila; o relatório
mostrou `queued=0`, `dropped=0` e zero erros de framing, rejeições ou duplicatas.

O assinante independente recebeu sequências 178–180 antes da interrupção e
187–195 após a reconexão, com `boot_id=479277074`; 181–186 não foram recebidas.
Havia pelo menos quatro leituras em RAM antes do reboot, mas o ensaio não
identifica individualmente quais das seis sequências ausentes estavam na fila ou
foram transmitidas durante a reinicialização. O resultado demonstra que a fila
anterior não foi recuperada, coerente com a ausência de persistência e ACK UART.

##### Piloto direto — descoberta integrada à telemetria v1

O nó `d1_mini_data_v1_dynamic_node` (ESP8266) ou
`esp32dev_data_v1_dynamic_node` usa o mesmo seletor do diagnóstico. No canal 1,
aceita anúncios do perfil de dados com o `network_id` configurado, confirma
um candidato com três respostas unicast e o usa como destino ESP-NOW. Os tipos
4/5/6 (anúncio/sondagem/resposta) usam o mesmo formato de descoberta v2, mas
não cruzam com os tipos 1/2/3 do diagnóstico. Um gateway de diagnóstico não
atrai tráfego do nó de dados. A descoberta identifica a placa, sem autenticação.

A última associação confirmada fica em NVS `ts-data-node` no ESP32 ou no
offset 1024 da EEPROM emulada no ESP8266. O nó carrega a preferência no boot,
mas precisa ouvir um anúncio e reconfirmá-la. Três falhas de sondagem ou seis
segundos sem anúncio invalidam o candidato selecionado; o próximo precisa
ter confirmação válida. A seleção fica estável enquanto saudável; na falta
de preferência confirmada, desempata por MAC. Não há seleção por RSSI nesta
etapa. A EEPROM carrega os primeiros 1088 bytes para preservar os slots MQTT;
firmwares antigos que gravam com buffer menor podem apagar a preferência do
nó, que nesse caso redescobre o gateway. Não há migração dos registros do probe.

O nó gera uma leitura sintética `42/25/23.5` a cada ~2 s (após sondagem pendente
quando associado), mantém `node_id` e `boot_id` durante a troca e conta os
intervalos sem rota. Não reenvia leituras perdidas. O `queued` no serial
significa aceitação pelo driver ESP-NOW; confira entrega no broker. O envelope
v1, a UART e o JSON em `terrasmart/data/v1` mantêm seus formatos anteriores;
o nó de destino fixo continua compatível com o rádio atualizado.

O rádio piloto UART precisa receber a nova imagem para anunciar e responder.
Ele para de anunciar e responder enquanto grava o próprio OTA; a descoberta
não mede disponibilidade da UART, do front-end MQTT ou do broker. Falhas
somente nesses trechos ainda podem deixar o nó associado ao mesmo rádio.
O front-end existente continua usando a MAC configurada do rádio do **seu** par.

**Roteiro de bancada:** para o primeiro teste, use
`esp32dev_data_v1_radio_gateway` no rádio e `esp32dev_data_v1_mqtt_gateway` no
front-end ESP32 do par a 115200 baud. Para o ESP8266 como front-end, use
`esp32dev_data_uart_bench` e `d1_mini_uart_mqtt_bench` (ambos em `platformio-tests.ini`),
ambos a 9600. A MAC de rádio do par deve corresponder aos dois builds; os nós
dinâmicos não recebem essa configuração. Compile e grave por USB um ambiente
de nó de cada vez (monitor D1 a 74880, ESP32 a 115200). Exemplo:

```bash
pio run -e esp32dev_data_v1_radio_gateway
pio run -c platformio-tests.ini -e d1_mini_data_v1_dynamic_node -t upload --upload-port /dev/ttyUSBX
pio device monitor -b 74880 -p /dev/ttyUSBX
```

Substitua `/dev/ttyUSBX` pela porta que aparece ao conectar somente o D1 (`pio
device list`). Se o par rápido já está publicando com a UART a 115200, atualize
apenas o **rádio** com o build acima; o front-end atual pode continuar em uso.
Antes de ligar o rádio, abra um assinante com as credenciais de bancada, por
exemplo `mosquitto_sub -h <broker> -t 'terrasmart/data/v1' -v`, acrescentando as
opções de autenticação do broker.

1. Inicie o nó sem rádio: deve mostrar `Selected: none` e contar `no_gateway`.
   Ligue o rádio atualizado e confira `Candidate discovered` e `Selection: …
   confirmed`, sem reiniciar o D1. No assinante, filtre pelo `node_id` derivado
   da `Node STA MAC` exibida no D1 e confirme o `boot_id` da serial, o
   `radio_gateway_id` do rádio selecionado, o `gateway_id` do front-end e pelo
   menos três leituras `id=42`, `type=25`, `data=23.5` com sequências crescentes.
   Se houver seleção sem publicação, compare `Accepted` e `uart_forwarded`
   no rádio com `published` no front-end para isolar onde o fluxo parou.
2. Reinicie o nó e verifique a preferência carregada, a reconfirmação antes de
   enviar, `node_id` estável e um novo `boot_id`. Confirme também que o nó fixo
   continua publicando pelo mesmo rádio.
3. Configure um segundo par com sua própria MAC de rádio e UART. Desligue o
   rádio selecionado e confirme no broker que as próximas leituras chegam pelo
   segundo par, com o mesmo `node_id`/`boot_id` e novos IDs de gateway. Meça lacuna,
   perdas e duplicatas e verifique que o retorno do primeiro rádio não provoca
   alternância. Um rádio de diagnóstico sozinho não deve ser selecionado.

**Verificação de código:** builds dos nós ESP32/ESP8266, rádios UART piloto,
front-ends piloto e ambientes afetados de diagnóstico e destino fixo aprovados.
Testes nativos de descoberta (incluindo separação de perfis), associação, dados,
UART, OTA e identidade (17 casos, rodados por suíte) e 11 testes Python passaram.

**Bancada, 03/12/2026:** `/dev/ttyUSB0` identificou o rádio ESP32
`D4:E9:F4:02:E5:EC`. A gravação do aplicativo começou, mas o chip parou de
responder tanto pelo PlatformIO quanto por `esptool` a 115200 baud. Na retomada,
a serial mostrou que o rádio ainda inicializa o piloto anterior a 115200 baud,
sem os contadores de descoberta. Repetir a atualização com o rádio alimentado
diretamente por USB e com a UART do par temporariamente desconectada.

O D1 `EC:FA:BC:D4:E7:33` foi gravado e verificado em `/dev/ttyUSB1`. A serial
confirmou o firmware dinâmico no canal 1 (`network_id=0x54530101`), com
`Selected: none`, `queued=0`, `no_gateway` subindo e `send_errors=0`. A etapa
sem gateway foi confirmada; a descoberta e a publicação no broker aguardam o
rádio atualizado.

**Repetição com a UART isolada:** a gravação USB do rádio voltou a falhar;
a tentativa a 115200 baud reportou interrupção do fluxo serial. O rádio ainda
inicializou com a imagem anterior. O front-end `gw-383E51D3E374` apareceu em
`/dev/ttyUSB2` e confirmou `WiFi=1 MQTT=1` e UART a 115200 baud. O próximo caminho
é reconectar a UART e usar o [OTA do rádio piloto](ota.md#ota-do-gateway-de-rádio-piloto),
com a imagem `esp32dev_data_uart_fast_bench` e `target: 1`.

**Bancada ponta a ponta aprovada, 03/12/2026:** após reconectar a UART, o OTA
de 775.888 bytes terminou com `OTA target 1: complete`. Quando o rádio voltou,
o D1 descobriu `D4:E9:F4:02:E5:EC` e registrou `Selection: … confirmed`, sem
reiniciar. O rádio registrou 93 leituras aceitas e encaminhadas no intervalo
observado, sem rejeições, descartes de fila/UART ou erros de descoberta. Um
assinante MQTT independente recebeu ao vivo as sequências 231–233 em
`terrasmart/data/v1`, com `node_id=node-ECFABCD4E733`, `boot_id=2608949398`
(igual ao da serial do D1), `radio_gateway_id=rgw-D4E9F402E5EC`,
`gateway_id=gw-383E51D3E374` e `reading={id:42,type:25,data:23.5}`. O ensaio
confirma descoberta, associação e início automático de telemetria sintética;
a reconfirmação após reboot do nó e a troca para um segundo par não foram
testadas nesta bancada.

##### Seleção por qualidade observada

O nó agora compara os candidatos confirmados usando somente o enlace que ele
próprio observa. Cada resposta de sondagem transforma a latência em uma
pontuação de `0` a `1000`: até 2 ms vale `1000`; de 2 a 20 ms, cada ms
adicional custa 30 pontos (6 ms = `880`, 8 ms = `820`). Acima de 20 ms, a
queda é mais gradual, até perto de `100` antes do timeout de 800 ms. Um timeout
vale `0`. A pontuação é suavizada
com média móvel exponencial, dando peso 3 à história e peso 1 à amostra nova.
Assim, a taxa de resposta continua influenciando a métrica: perdas e timeouts
reduzem a pontuação, sem depender de RSSI indisponível no callback ESP-NOW
atual.

Enquanto o gateway selecionado estiver saudável, um candidato alternativo só
precisa de três confirmações, pelo menos seis amostras concluídas para cada
rádio e vantagem superior a 10% em três respostas consecutivas. Trocas por
qualidade só são avaliadas após 30 s na rota atual; o failover por perda de
enlace não espera esse prazo. Sem rota ativa, a associação persistida tem
preferência se reconfirmada; nos demais casos, vale a pontuação, com desempate
pela MAC. O relatório serial
passa a exibir `quality` e `quality_samples` por candidato.

Para a bancada atual, com A mais distante e B próximo do Wemos, mantenha os
dois gateways ligados e observe no D1 as linhas `quality=`. Se B sustentar a
vantagem exigida, procure `Quality switch:` e confirme no MQTT a troca sem
mudança de `boot_id`. Se as latências se sobrepuserem ou a diferença for breve,
manter A é esperado. A latência mede o tempo de ida e volta da sondagem
ESP-NOW, incluindo processamento; não é uma medida de distância ou RSSI, nem
de disponibilidade da UART ou do broker. A nova curva abaixo de 50 ms foi
validada com amostras simuladas em teste nativo; a confirmação física está
pendente.

**Preparação do par B:** os ambientes `esp32dev_data_uart_fast_bench_b` e
`esp32dev_uart_mqtt_fast_bench_b` reutilizam os firmwares rápidos e usam a
identidade de rádio `38:3E:51:D4:0E:80`. Ambos foram gravados por USB a 115200
baud com hash verificado, respectivamente em `/dev/ttyUSB0` (rádio) e
`/dev/ttyUSB2` (MQTT, `gw-383E51D3E558`). As portas podem mudar; confirme a MAC
antes de regravar. Ambos inicializaram com UART a 115200; o front-end B conectou
ao Wi-Fi e ao MQTT. Ao iniciar o monitor do D1, o nó reiniciou, descobriu os
dois rádios e selecionou novamente A. B respondeu às sondagens sem erros; o
broker recebeu as sequências 15–17 pelo par A com `boot_id=2142872547`. A entrega
de telemetria pela UART do par B e a troca sem reiniciar o D1 ainda serão
verificadas no próximo ensaio.

**Troca A → B:** com a UART física de B conectada, o desligamento do par A
fez o D1 passar a publicar pelo par B (`gw-383E51D3E558`,
`rgw-383E51D40E80`) com o mesmo `node_id` e `boot_id=2142872547`. O assinante
MQTT independente mediu 7,97 s entre a última leitura de A (`23951`) e a
primeira de B (`23955`): as sequências `23952`–`23954` não chegaram. B
continuou publicando em sequência. O retorno de A ainda precisa ser observado
para verificar que o nó mantém B enquanto estiver saudável.

Após religar A, o assinante observou mais de 40 leituras consecutivas por B,
até a sequência `24002`, sem nova leitura por A. A ausência de alternância
confirma a estabilidade da seleção enquanto B permanece saudável; a volta do
rádio A não causou flapping.

**Implementação da seleção por qualidade:** o nó passou a calcular `quality`
de `0` a `1000` a partir da latência das sondagens e dos timeouts, com média
móvel exponencial (histórico com peso 3). Respostas até 50 ms recebem `1000`;
respostas até o timeout de 800 ms degradam linearmente até `100`; timeout
recebe `0`. Um candidato alternativo precisa estar confirmado, superar o
selecionado em 10% e repetir essa vantagem em três sondagens consecutivas para
causar a troca. O relatório exibe `quality` e `quality_samples`; a regra não
usa RSSI, pois o callback ESP-NOW das plataformas atuais não o fornece.
Testes nativos de qualidade, suítes nativas, Python e builds ESP32/ESP8266 do
nó dinâmico passaram. A validação física dessa nova regra ainda depende de
aproximar B, observar a troca sem desligar A e depois inverter as posições.

**Primeira bancada da métrica, 04/12/2026:** com A a aproximadamente 3 m e B a
aproximadamente 20 cm do D1 `EC:FA:BC:D4:E7:33`, ambos alimentados e ativos,
o firmware `feature/espnow-gateway-quality-selection` foi gravado no Wemos em
`/dev/ttyUSB1`. Os dois candidatos foram descobertos e confirmados. A mediu
latência de 2–3 ms e B também 2–3 ms; ambos permaneceram em `quality=1000`, sem
timeouts, com `quality_samples` crescendo. A associação persistida de A foi
reconfirmada, o nó publicou sem `send_errors` e permaneceu selecionado em A
durante aproximadamente 42 s de observação. Não houve `Quality switch` nem
flapping, comportamento esperado porque a diferença observada não atingiu a
margem de 10%. O ensaio confirma estabilidade e coleta dos indicadores, mas
não confirma ainda uma troca causada por qualidade superior. A calibração pode
ser refinada futuramente para diferenciar latências excelentes abaixo de 50 ms;
não alterar essa margem sem novo teste de estabilidade.

**Proteção contra trocas frequentes:** a faixa de até 50 ms foi mantida.
Uma troca por qualidade exige pelo menos seis amostras concluídas de cada
rádio, três respostas consecutivas do candidato com vantagem superior a 10%
e 30 s desde a última seleção. A sequência de vantagem zera se a condição
deixa de valer, se o candidato sofre timeout ou se a seleção muda. A espera
de 30 s não se aplica ao failover por perda de anúncios ou de respostas.

**Simulação física com os dois pares ligados:** o ambiente exclusivo de
bancada `d1_mini_data_v1_quality_sim` adiciona 300 ms somente à pontuação do
rádio ativo no início da janela de 45–75 s, sem atrasar respostas nem suprimir
pacotes reais. No D1, B caiu para `792` e A (`1000`) assumiu aos 53 s, sem
timeout. O broker recebeu em sequência `27` (B) e `28` (A), com o mesmo
`boot_id=588599717` e intervalo de ~1,9 s. Até o fim da captura (108 s), não
houve troca de volta após retirar a penalidade. O D1 foi regravado com
`d1_mini_data_v1_dynamic_node` ao final. Passaram cinco testes nativos da suíte
de descoberta e os builds dinâmicos e diagnósticos ESP32/ESP8266. O efeito de
paredes no enlace real ainda precisa de ensaio sem a simulação.

**Curva de baixa latência com os dois pares reais, 04/12/2026:** após gravar
`d1_mini_data_v1_dynamic_node` no Wemos e selecionar A com B desligado, B foi
religado sem reiniciar o nó. B (`38:3E:51:D4:0E:80`) apareceu como candidato e
atingiu mais de seis amostras confirmadas. A teve leituras pontuais de 2–8 ms;
B, 2–3 ms. As pontuações suavizadas observadas se sobrepuseram (A ~942–976,
B ~942–982), sem timeouts durante a janela comparada. O nó manteve A, o mesmo
`boot_id=4182500511` e publicou pelo gateway A até a sequência 90; não houve
`Quality switch` nem flapping. Com esses ESP32 e nessa topologia, a diferença
de RTT continua menor que a margem configurada. O teste comprova estabilidade
com a curva mais sensível, mas uma preferência física por proximidade necessita
de RSSI ou outra medição que diferencie o enlace; não reduzir a histerese apenas
para forçar troca a partir dessas amostras sobrepostas.

**Ensaio com A mais distante e B próximo, 04/12/2026:** A foi movido para
outro cômodo antes de ligar B. Com B desligado, o nó recuperou A em cerca de
3 s; o broker confirmou publicação contínua pelo rádio A com o mesmo
`boot_id=1583413253`. Após ligar B, ambos foram descobertos e confirmados. Em
mais de 40 s de observação, A respondeu 209 de 213 sondagens (4 timeouts; ~98,1%)
e apresentou latências observadas de 2–8 ms. B respondeu 28 de 28 sondagens,
com latências de 2–4 ms. As pontuações estabilizaram em A `997`, B `1000`, sem
troca porque a diferença não ultrapassou a histerese de 10%; o broker continuou
recebendo pelo A e não houve flapping. O teste confirma que paredes e distância
desse local ainda não degradam suficientemente o enlace para justificar a
troca. Para a simulação de switch já verificada, consulte o ensaio instrumentado
acima; repetir com outra barreira física só se for conveniente e seguro.

#### PR 8 — integração multi-gateway no broker compartilhado

Para a evolução incremental de OTA com disponibilidade de telemetria e failover,
consulte [o plano de confiabilidade OTA](ota.md#plano-incremental-ota-confiável-e-disponibilidade).

- Validar pelo menos dois pares ESP-NOW/MQTT, cada par com sua própria UART e
  gateway MQTT conectado ao mesmo broker.
- Publicar dados no espaço comum acordado e incluir `node_id` e `gateway_id` no
  payload novo; status fica isolado por gateway.
- Direcionar comandos/OTA ao par e dispositivo corretos, com testes de que os
  outros gateways os ignoram.
- Usar tópicos de comando FDRS por gateway e exigir `gateway_id` nos comandos
  OTA globais; mostrar identidade e tópico de comando no portal de cada gateway.
- Definir deduplicação no consumidor se o mesmo node puder ser ouvido por mais
  de um gateway durante uma transição.

**Aceitação:** não há colisões de client ID/status, comandos executados pelo par
errado ou ambiguidade de origem no broker.

#### PR 9 — migração de produção e remoção do endereço fixo

- Preparar sequência de atualização, identificação de versões e rollback dos
  firmwares de gateways e nodes.
- Migrar por grupos após o piloto; confirmar recepção no Home Assistant, comandos
  e OTA antes de avançar cada grupo.
- Remover `GTWY_MAC`/endereçamento fixo somente depois de todos os dispositivos
  relevantes usarem e validarem o protocolo novo.

**Aceitação:** a frota migrada usa descoberta e IDs automáticos, com procedimento
documentado de recuperação para cada etapa.

#### Fora do escopo desta sequência — roteamento mesh

Repetidores, múltiplos saltos, propagação de rotas e recuperação de mesh não são
necessários para selecionar entre gateways diretamente alcançáveis. Permanecem
como uma iniciativa posterior, com proposta e testes próprios, após estabilizar
descoberta direta, identidade e integração MQTT multi-gateway. Não bloquear a
migração direta esperando implementação de mesh.

### Fase 0 — bancada, versões e baseline

**Hardware:** dois ESP32 para gateways ESP-NOW, um ESP32 para uso posterior como
roteador, um Wemos D1 mini sensor e um Wemos D1 mini para gateway MQTT.

**Implementação:**

- registrar versões do PlatformIO, ESP32 Arduino core, ESP8266 Arduino core e
  commit da FDRS;
- compilar os ambientes atuais `esp32dev_gateway`, `d1_mini_node`,
  `d1_mini_float_switch_node`, `d1_mini_relay_node` e
  `d1_mini_mqtt_gateway`;
- confirmar a fiação UART entre gateway ESP32 e gateway MQTT ESP8266, incluindo
  cruzamento RX/TX e níveis elétricos compatíveis;
- manter todos os rádios no canal 1;
- salvar os logs seriais de inicialização, ping, registro e envio de leitura;
- medir a taxa baseline de envio/ACK em distâncias e posições conhecidas.

**Testes:**

1. Um D1 mini sensor envia leituras ao ESP32 gateway existente.
2. Gateway ESP32 encaminha dados pelo UART e gateway MQTT publica no broker.
3. Confirmar que a telemetria chega ao tópico esperado sem alteração de payload.
4. Reiniciar cada placa isoladamente e registrar o tempo até voltar a comunicar.

**Aceitação para avançar:** todos os firmwares da topologia compilam e o caminho
sensor → ESP32 ESP-NOW → UART → D1 mini MQTT → broker está reproduzível.

**Comandos de build de referência:**

```bash
pio run -e esp32dev_gateway
pio run -e d1_mini_node
pio run -e d1_mini_float_switch_node
pio run -e d1_mini_relay_node
pio run -e d1_mini_mqtt_gateway
```

O upload e os testes de comunicação são feitos individualmente nas placas; não
subir um firmware experimental em todos os dispositivos ao mesmo tempo.

### Firmware de diagnóstico ESP-NOW/RSSI

#### Medição no nó ESP32 com gateways Data v1

O ambiente `esp32dev_data_v1_rssi_bench` usa Arduino-ESP32 3.2.1 (ESP-IDF
5.4) somente para este ensaio. Reutiliza a descoberta Data v1 para sondar os
rádios no canal 1 e copia `rx_ctrl->rssi` no callback ESP-NOW. Na serial a
115200 baud, `rssi_median_dbm` é a mediana das últimas até nove respostas
válidas por MAC (`rssi_samples`). Compare também `replies` e `timeouts`.
Neste ambiente de bancada, o nó pode trocar para um rádio confirmado com
mediana pelo menos 6 dB melhor. São necessárias seis amostras por rádio,
três respostas consecutivas do candidato mantendo a vantagem e dez segundos
na rota atual. Um timeout limpa a janela de RSSI do respectivo rádio. O
failover por perda de enlace continua imediato após a detecção, sem esperar
a margem de RSSI. O nó não envia telemetria sintética nem grava associação.
Os outros ambientes mantêm a seleção por qualidade das sondagens.

```bash
pio run -c platformio-tests.ini -e esp32dev_data_v1_rssi_bench
pio run -c platformio-tests.ini -e esp32dev_data_v1_rssi_bench -t upload --upload-port /dev/ttyUSB0
pio device monitor --port /dev/ttyUSB0 --baud 115200
```

Confirme a porta do nó antes do upload. Com dois rádios usando o firmware de
gateway Data v1, aguarde `rssi_samples=9` para ambos. Inverta as posições ou
atenue um dos rádios e aguarde renovar as nove respostas por MAC antes de
comparar novamente. O gateway FDRS de produção sem anúncios Data v1 não é
descoberto por este ensaio.

**Compilação:** passaram o ambiente RSSI e os ambientes de nó dinâmico
Data v1 para ESP32 e ESP8266. **Bancada 09/12/2026:** upload verificado e
inicialização confirmada no ESP32 `B4:BF:E9:33:F4:98` no canal 1. Com A
alimentado pela fonte, o nó registrou −50 dBm e 20/20 respostas. Após
desconectar a UART do rádio B, a flash de 4 MB voltou a ser detectada e a
gravação de `esp32dev_data_uart_fast_bench_b` passou com hash verificado.
Com ambos ligados, uma janela cheia de nove respostas por rádio mostrou
A (`D4:E9:F4:02:E5:EC`) a −50 dBm e B (`38:3E:51:D4:0E:80`) a −23 dBm,
ambos com 10/10 respostas e `quality=940`. O nó continuou selecionando A
porque o diagnóstico não usa RSSI para decidir a rota. A última leitura
mostrou A a −49 dBm (13/13) e B a −23 dBm (12/12). A comparação após
alterar a posição dos rádios ainda está pendente.

**Bancada da seleção por RSSI:** com os dois rádios ligados, o nó confirmou A
primeiro e depois registrou `RSSI switch` para B (−20 dBm contra −48 dBm),
sem timeouts. Para testar recuperação, desligue somente o rádio B e aguarde
o nó selecionar A; religue B e confirme uma nova linha `RSSI switch` para B.

**Ciclo de failover e retorno confirmado (09/12/2026):** em uma captura
serial contínua, B expirou às 01:13:43 e o nó confirmou A no mesmo segundo.
Após religar B, o nó o redescobriu às 01:14:40 e voltou para ele às 01:14:54
(14 s após a redescoberta), por RSSI de −22,5 dBm contra −50 dBm no A. Não
houve reboot do nó entre as duas trocas. O ensaio valida a seleção por
sondagens ESP-NOW; este ambiente não envia telemetria de sensores.

#### Diagnóstico inicial de recepção

Para a investigação da Fase 1, o repositório oferece firmwares isolados que não
alteram nem substituem os firmwares FDRS de produção:

```bash
pio run -c platformio-tests.ini -e esp32dev_espnow_probe_gateway_1
pio run -c platformio-tests.ini -e esp32dev_espnow_probe_gateway_2
pio run -c platformio-tests.ini -e d1_mini_espnow_probe_receiver
```

Procedimento de bancada:

1. Gravar `esp32dev_espnow_probe_gateway_1` em um ESP32 e
   `esp32dev_espnow_probe_gateway_2` no outro. Os dois builds transmitem o mesmo
   protocolo; a identidade do gateway é a MAC STA de fábrica lida do rádio, não
   um ID constante de build.
2. Gravar `d1_mini_espnow_probe_receiver` no Wemos D1 mini que será o node.
3. Abrir os monitores dos ESP32 a 115200 baud e o monitor do receptor D1 mini a
   74880 baud. O ESP8266 do build de diagnóstico usa 74880 baud para que tanto
   as mensagens de boot quanto os marcadores de estágio da aplicação sejam
   legíveis. Cada ESP32 exibe a MAC STA de fábrica, canal, sequência transmitida
   e resultados do callback de envio.
4. O Wemos exibe uma entrada por MAC gateway observada, contagem de pacotes,
   última sequência e idade da última recepção. O callback apenas valida/copia
   para uma fila limitada; a atualização da tabela e impressão ocorrem no loop.
   Repetir mudando distância, posição e obstruções, e guardar os logs.
5. Repetir com cada transmissor individualmente e com os dois ativos.

O beacon de diagnóstico v1 tem 9 bytes: magic `TS`, versão, tipo, canal e
sequência `uint32_t`; a MAC de origem fornecida pelo callback é sua identidade
estável. O receptor valida tamanho, magic, versão, tipo e canal, e mantém até oito
MACs observadas. Quadros recebidos além da capacidade da fila/tabela são contados
como descartes, sem alocação dinâmica.

Nos cores efetivamente configurados (ESP8266 Arduino 3.1.2 e ESP32 Arduino
2.0.17), a assinatura do callback ESP-NOW usado recebe MAC, dados e comprimento;
não inclui RSSI. Por isso o firmware reporta RSSI como indisponível. Não
interpretar o status do callback de envio do transmissor como RSSI ou como
confirmação de que o receptor processou o anúncio. A prova de RSSI por sniffer ou
interface promiscuous continua fora desta PR, conforme a restrição de não usar
metadados privados/não documentados no firmware de produção.

**Resultado de bancada relatado:** dois ESP32 transmissores foram recebidos
simultaneamente pelo receptor de diagnóstico ESP32. Os logs mostraram os MACs
`38:3E:51:D4:0E:80` e `38:3E:51:D3:E3:74`, 551 callbacks de recepção, zero
pacotes inválidos, zero descartes de fila e zero pacotes sem rastreamento. Isso
valida broadcast ESP-NOW ESP32→ESP32 para o probe; não valida a recepção pelo D1
mini, RSSI, estabilidade após reboot, alcance ou o fluxo FDRS de produção.

#### Diagnóstico seguinte — enlace de descoberta com node D1 mini

Os probes de descoberta abaixo são experimentais e independentes do FDRS de
produção. Eles reproduzem o endereço lógico atual do gateway (`AA:BB:CC:DD:EE:01`)
e mantêm a MAC de fábrica do D1 mini como identidade/transmissor do node. O
gateway ESP32 imprime a MAC STA de fábrica e a MAC ativa após aplicar o endereço
FDRS; o node imprime sua MAC de fábrica e o MAC de destino configurado.

Builds:

```bash
pio run -c platformio-tests.ini -e esp32dev_discovery_gateway_probe
pio run -c platformio-tests.ini -e esp32dev_discovery_gateway_probe_2
pio run -c platformio-tests.ini -e d1_mini_discovery_node_probe
pio run -c platformio-tests.ini -e d1_mini_discovery_node_probe_2
```

Procedimento:

1. Gravar `esp32dev_discovery_gateway_probe` no ESP32 e
   `d1_mini_discovery_node_probe` no Wemos. Manter ambos no canal 1 e próximos
   durante a primeira execução.
2. Abrir o monitor ESP32 a 115200 baud e o monitor D1 mini a 74880 baud.
   Confirmar no ESP32 `Active STA MAC: AA:BB:CC:DD:EE:01`; a MAC de fábrica deve
   permanecer exibida separadamente. No node, confirmar a MAC de fábrica e o
   mesmo canal.
3. O gateway transmite beacon broadcast a cada segundo. O node conta beacons
   recebidos e envia uma sondagem unicast a cada dois segundos para o endereço
   ativo do gateway. O gateway responde com o mesmo número de sequência.
4. Comparar no node `Beacons received`, callbacks de envio, `replies`, timeouts e
   latência; no gateway comparar callbacks, sondagens válidas e falhas ao
   cadastrar/enfileirar/responder ao MAC de origem recebido.
5. Repetir com o gateway FDRS de produção e o node de produção somente após o
   protocolo experimental validar a diferença entre endereço STA de fábrica e
   endereço ESP-NOW ativo. Não operar os dois firmwares de gateway no mesmo canal
   ao mesmo tempo durante a comparação.
6. Para exercitar dois candidatos, gravar `esp32dev_discovery_gateway_probe`
   no primeiro ESP32 e `esp32dev_discovery_gateway_probe_2` no segundo; use um
   node com `d1_mini_discovery_node_probe`. Os endereços ativos serão
   `AA:BB:CC:DD:EE:01` e `AA:BB:CC:DD:EE:02`. O node alterna sondagens unicast
    entre os dois e reporta beacons, respostas e timeouts por MAC. Ambos os
    ambientes do node sondam os dois candidatos; o sufixo `_2` apenas altera o
    endereço de gateway mostrado na inicialização. Para um teste isolado,
    mantenha ligado somente o gateway desejado e considere os timeouts do outro.

Critério para iniciar a implementação de descoberta no node: beacons recebidos
repetidamente e respostas de sondagem com sequência correspondente, sem timeout
contínuo, com MAC/endereço ativo e canal registrados. O status do callback de
envio sozinho não conta como confirmação da aplicação.

**Bancada de 05/11/2026:** `ttyUSB2` (MAC de fábrica
`D4:E9:F4:02:E5:EC`) operou como gateway de diagnóstico com endereço ativo
`AA:BB:CC:DD:EE:01`, canal 1. Em um teste separado, `ttyUSB4` (MAC de fábrica
`38:3E:51:D3:E3:74`) executou o receptor ESP32 e recebeu 15 beacons válidos
desse gateway; o relatório registrou zero lacunas estimadas, duplicatas,
pacotes inválidos e descartes de fila. É uma amostra curta de broadcast
ESP32 → ESP32, sem prova de unicast ou do D1 mini. Ao final, `ttyUSB4` foi
regravado como gateway de diagnóstico `AA:BB:CC:DD:EE:02`.

O upload do probe para o D1 mini em `ttyUSB3` falhou duas vezes por timeout de
conexão. Após reset pela serial, o ROM informou `boot mode:(7,7)` e `waiting
for host`, portanto não houve execução do probe nem validação ESP8266 ↔ ESP32.
Verificar conexões externas e níveis de boot do ESP8266 (GPIO15/D8 baixo;
GPIO2/D4 alto; GPIO0/D3 alto para executar ou baixo para gravação), além de
RX/TX e reset automático, antes de repetir o upload. A comunicação direta
bidirecional com os dois gateways e o critério para avançar permanecem pendentes.

O resultado de bancada deve registrar separadamente se a camada de
recepção/monitor do rádio permite associar RSSI de forma confiável a cada
anúncio ESP-NOW nas placas reais. Não adotar modo promiscuous, layout privado de
metadados do SDK ou API não documentada no firmware de produção sem uma prova
isolada de coexistência e estabilidade. Se RSSI não puder ser obtido de forma
suportada no D1 mini, revisar a escolha de gateway para uma métrica de enlace
baseada em ACKs/entrega ou rever a plataforma antes da fase de seleção.

#### Descoberta dinâmica experimental

`src/espnow_discovery_node.cpp` implementa uma prova isolada para ESP32 e
ESP8266. O node descobre até quatro endereços de rádio a partir dos beacons do
probe de gateway acima, cadastra peers, sonda cada candidato em rodízio e exige
três respostas consecutivas com sequência correspondente antes de selecioná-lo.
Mantém a seleção enquanto o candidato anuncia e responde; três falhas
consecutivas ou seis segundos sem beacon invalidam a seleção. Candidatos
expirados liberam o peer. Depois da perda, um candidato já confirmado pode ser
selecionado. Caso vários já estejam confirmados, desempata pelo endereço MAC;
não troca enquanto o atual continua válido. A latência é apenas registrada:
esta versão não escolhe o melhor sinal nem compara qualidade de enlace.

O protocolo de descoberta experimental v2 é independente do envelope de dados
`multi-gateway-protocol-v1.md`. Ele usa exatamente 13 bytes, codificados
explicitamente em little-endian:

| Offset | Tamanho | Campo |
| ---: | ---: | --- |
| 0 | 2 | magic ASCII `TS` |
| 2 | 1 | versão `2` |
| 3 | 1 | tipo: beacon `1`, probe `2`, reply `3` |
| 4 | 1 | canal |
| 5 | 4 | `network_id` |
| 9 | 4 | sequência |

Node e gateway rejeitam comprimento, magic, versão, tipo, canal ou rede
incompatíveis; `wrong_network` conta os quadros de outra rede. O valor padrão
de bancada é `0x54530101`, substituível em cada build por
`-DTERRASMART_DISCOVERY_NETWORK_ID=<valor>`. Ele não é segredo nem prova de
autorização. O formato v2 rejeita o antigo v1 de 9 bytes, que continua utilizado
somente pelo probe independente `espnow_rssi_probe.cpp`; para testar descoberta,
regravar node e gateways juntos. As evidências anteriores referem-se ao v1.
O endereço de rádio é a MAC ativa do gateway e ainda não há identidade de fábrica
no payload ou autenticação. Esta prova não deve ser integrada ao transporte de
produção nem usada para autorizar dispositivos. A associação é somente em RAM.
A fila de recepção tem capacidade
efetiva de 15 eventos e a tabela tem quatro entradas; descartes e tabela cheia
são contados. O callback copia eventos, e o loop faz a seleção e mantém peers.

Compilação e bancada:

```bash
pio run -c platformio-tests.ini -e esp32dev_discovery_node_experimental
pio run -c platformio-tests.ini -e d1_mini_discovery_node_experimental
pio run -c platformio-tests.ini -e esp32dev_discovery_gateway_probe
pio run -c platformio-tests.ini -e esp32dev_discovery_gateway_probe_2
pio run -c platformio-tests.ini -e esp32dev_discovery_gateway_other_network
pio test -c platformio-native.ini -e native -f test_discovery_packet
```

Gravar os dois gateways em ESP32 distintos e o node experimental em uma terceira
placa; usar baud 115200 para ESP32 e 74880 para ESP8266. Observar `Candidate
discovered`, os contadores de beacons e respostas e `Selection: ... confirmed`.
Desligar o gateway selecionado e acompanhar expiração e troca para o outro;
religá-lo e verificar que não ocorre alternância enquanto o selecionado responde.
Os dois candidatos devem ter endereços ativos diferentes. Confirmar também
reboot, beacons e respostas fora de ordem e falhas sustentadas antes de usar os
resultados para implementar seleção em produção.

**Bancada v2 com rede incompatível:** D1 mini `EC:FA:BC:D4:E7:33`
(`ttyUSB3`) e gateway `...:01` (`ttyUSB0`) usaram rede `0x54530101`;
gateway `...:02` (`ttyUSB2`) usou `0x54530102`. O node selecionou 01 e
confirmou 30/30 sondagens, enquanto o contador `wrong_network` chegou a 29
e 02 não entrou na tabela. Com o probe de endereços fixos, sondagens enviadas
à rede incompatível não geraram respostas: sete timeouts para 02 versus oito
respostas de oito sondagens para 01; o gateway incompatível contabilizou
quadros de outra rede e zero sondagens válidas. A entrega dos quadros unicast
foi observada apenas de forma agregada no contador do gateway, que também recebe
beacons da rede diferente. Depois, com os dois gateways na mesma rede, o node
confirmou 15/15 sondagens para cada um; ao colocar 01 em reset, selecionou 02
e permaneceu nele após o retorno e confirmação de 01. Outros quadros inválidos
foram observados e não tiveram origem identificada. Testes nativos cobrem layout,
sequência, tamanho, magic, versão, tipo, canal e rede incompatível.

**Bancada de 05/11/2026:** os ambientes de node ESP32 e ESP8266 compilaram. O
ESP32 de MAC `38:3E:51:D3:E3:74` recebeu o node experimental, mas após mudança
de porta/cabeamento reiniciou repetidamente com `Brownout detector was triggered`
ao ligar o Wi-Fi. O gateway `D4:E9:F4:02:E5:EC` inicializou e anunciou no canal 1.
Assim, não há ainda evidência de descoberta, unicast ou failover deste novo
firmware. Verificar alimentação/cabo/hub do node e repetir com um terceiro
dispositivo funcional para validar os dois gateways simultaneamente; o D1 mini
também precisa passar pelo teste físico descrito acima.

**Nova bancada com três ESP32:** os três firmwares foram gravados e executados
no canal 1. A numeração abaixo é a observada durante este ensaio e pode mudar
após reconexão USB:

| Papel | Porta | MAC STA de fábrica | MAC de rádio ativa |
| --- | --- | --- | --- |
| Gateway 01 | `/dev/ttyUSB2` | `D4:E9:F4:02:E5:EC` | `AA:BB:CC:DD:EE:01` |
| Gateway 02 | `/dev/ttyUSB0` | `38:3E:51:D3:E3:74` | `AA:BB:CC:DD:EE:02` |
| Node experimental | `/dev/ttyUSB1` | `38:3E:51:D4:0E:80` | MAC de fábrica |

O node identificou os dois candidatos e recebeu respostas unicast com a
sequência esperada. Em um relatório da primeira execução, gateway 01 tinha 26
sondagens e 26 respostas, e gateway 02 tinha 38 sondagens e 38 respostas; ambos
tinham zero timeouts. O node reportou zero descartes de fila, respostas sem
correspondência, tabela cheia e erros de peer/envio. Houve um pacote inválido
no node, sem diagnóstico adicional de sua origem. Não inferir taxa de perda de
broadcast apenas a partir dessas contagens.

Com 02 selecionado, mantê-lo em reset por 20 segundos levou à expiração do
candidato e à seleção de 01, previamente confirmado. Após liberar 02, o node o
redescobriu e continuou selecionando 01 mesmo depois de três respostas válidas
do 02. Repetido no sentido contrário, com 01 em reset por 18 segundos, o node
passou a 02 e permaneceu nele após o retorno e confirmação de 01. Isto testa
indisponibilidade de rádio por reset, não todas as causas de falha de enlace.

O contador do gateway foi corrigido para distinguir beacons válidos de outro
gateway de quadros inválidos; também foi adicionada exclusão mútua à fila de
respostas entre o callback Wi-Fi e o loop do ESP32. Ambos os gateways foram
regravados e continuaram respondendo às sondagens. A segunda execução de
failover foi realizada após essa alteração. Outros quadros inválidos foram
observados nos gateways, sem identificação da origem; não foram tratados como
falhas de entrega das sondagens. Estes resultados validam somente a descoberta
e a troca direta do protocolo de diagnóstico entre ESP32, sem RSSI, tráfego FDRS,
MQTT, mesh, autenticação ou teste em ESP8266.

**Bancada posterior com D1 mini ESP8266:** o node experimental já gravado em
`/dev/ttyUSB3` iniciou com MAC STA `E8:DB:84:93:4F:E0`. Com o gateway ESP32 de
MAC de fábrica `D4:E9:F4:02:E5:EC` no endereço ativo `AA:BB:CC:DD:EE:01`, o
node registrou 215 sondagens e 215 respostas correspondentes, sem timeouts ou
descartes no relatório observado. Depois de regravar esse mesmo ESP32 como
gateway `AA:BB:CC:DD:EE:02`, o D1 mini também o descobriu e confirmou 20 de 20
sondagens, sem timeouts. O teste comprova comunicação bidirecional direta com
essa placa nos dois endereços, não com dois gateways simultaneamente.

Com os gateways ativos simultaneamente, o D1 mini recebeu somente o gateway
`D4:E9:F4:02:E5:EC`, mesmo com o outro gateway visível ao node ESP32. O mesmo
ocorreu ao trocar os endereços ativos das placas, e ao colocar o gateway
`D4:E9:F4:02:E5:EC` em reset: o D1 mini expirou a seleção, mas não recebeu
anúncios do outro ESP32 durante a janela observada. Não foi identificada a causa;
o usuário confirmou que as placas já estavam próximas, separadas e alimentadas
por USB durante o teste. O caminho de rádio ainda precisa ser investigado.
Não tratar essa observação como prova de incompatibilidade geral do ESP8266.
Faltam recepção simultânea dos dois candidatos no D1 mini, respostas unicast de
ambos e teste de failover antes de declarar esse cenário aprovado.

**Isolamento adicional:** o receptor simples `d1_mini_espnow_probe_receiver`,
sem tabela de peers no caminho de recepção, também observou somente o gateway
02, enquanto o node ESP32 observou ambos. Com `d1_mini_discovery_node_probe`,
que sonda os endereços fixos mesmo sem receber beacon, o ESP32 com MAC de
fábrica `38:3E:51:D4:0E:80` recebeu sondagens da MAC do D1 e tentou responder,
mas o D1 contabilizou 44 sondagens para ele e nenhuma resposta; para o outro
gateway registrou 44 respostas de 44 sondagens. No gateway com falha, os
callbacks de envio de resposta falharam enquanto o ESP32 de diagnóstico estava
em reset, indicando que o problema não se limita à tabela de descoberta. Uma
tentativa experimental de fixar a taxa ESP-NOW em 1 Mbps e reduzir a potência
de transmissão nesse ESP32 não restabeleceu a recepção no D1. Não há evidência
suficiente para concluir se a causa é hardware, configuração ou outra diferença
na camada de rádio. Os testes temporários de taxa/potência foram removidos; o D1
foi novamente gravado com o node experimental e os dois ESP32 ficaram com os
gateways de diagnóstico 01 (`ttyUSB1`) e 02 (`ttyUSB2`).

**Investigação adicional do enlace:** o problema foi reproduzido também com o
ESP32 de MAC `38:3E:51:D3:E3:74` como gateway, usando o mesmo firmware e MAC
ativa `AA:BB:CC:DD:EE:01`. O D1 continuou recebendo somente o gateway de MAC
de fábrica `D4:E9:F4:02:E5:EC`; ao mantê-lo em reset, o node expirou sua
seleção e não descobriu o outro gateway durante 26 segundos. Num ensaio isolado
em canal 6, o D1 em monitor de rádio temporário não detectou quadros da placa
`38:3E:51:D4:0E:80`, enquanto um monitor ESP32, no mesmo canal, detectou seus
quadros. Esses monitores serviram apenas para diagnóstico; não foram incorporados
ao firmware. Os testes com MAC de fábrica, taxa de 1 Mbps e potência reduzida
não produziram recepção no D1. A causa raiz continua indeterminada: os resultados
apontam para o caminho de rádio, mas não permitem distinguir defeito de placa,
interferência ou incompatibilidade de configuração. Não houve correção validada;
permanecem pendentes recepção bidirecional e failover do D1 com dois gateways.

**Comparação com um segundo D1 mini:** gravou-se o mesmo ambiente
`d1_mini_discovery_node_experimental` no novo D1, MAC de fábrica
`EC:FA:BC:D4:E7:33`, conectado em `/dev/ttyUSB4`. Os dois D1 permaneceram
ligados simultaneamente no canal 1, assim como os gateways de diagnóstico
`AA:BB:CC:DD:EE:01` (`/dev/ttyUSB0`, MAC de fábrica
`38:3E:51:D3:E3:74`) e `AA:BB:CC:DD:EE:02` (`/dev/ttyUSB2`, MAC de fábrica
`D4:E9:F4:02:E5:EC`). As portas refletem somente esta sessão.

O novo D1 identificou os dois gateways e confirmou sondagens unicast com ambos:
em um relatório, 22 sondagens e 22 respostas por gateway, zero timeouts, quadros
inválidos, descartes de fila, respostas não correspondentes e erros de peer ou
envio. O D1 anterior, `E8:DB:84:93:4F:E0`, continuou observando somente o
gateway 02. Os dois receivers tinham o mesmo firmware e usavam posições e
conexões USB distintas; a comparação não determina qual diferença do enlace
causou o resultado.

No novo D1, manter o gateway 02 em reset por 22 segundos provocou seleção do
gateway 01, previamente confirmado; após o retorno de 02, o node o redescobriu
e permaneceu em 01. Repetir com 01 em reset por 22 segundos provocou seleção de
02, mantida após o retorno de 01. Durante a interrupção de 02, o D1 anterior
expirou sua seleção e permaneceu sem gateway até 02 voltar, quando confirmou
novamente o enlace. Os resultados validam descoberta e failover do **novo** D1
em bancada; não demonstram uma correção para o D1 anterior. Para isolar sua
falha, comparar as placas mantendo sua posição física e alternando as portas/cabos
USB entre elas. Em 05/11/2026, `/dev/ttyUSB3` identificou o D1 antigo
`E8:DB:84:93:4F:E0`; `/dev/ttyUSB4` identificou o novo D1
`EC:FA:BC:D4:E7:33`. Os gateways estavam em `/dev/ttyUSB0` (MAC de fábrica
`38:3E:51:D3:E3:74`, ativo `...:01`) e `/dev/ttyUSB2` (MAC de fábrica
`D4:E9:F4:02:E5:EC`, ativo `...:02`).

Foi feito um teste cruzado sem mover nenhum D1: os dois ESP32 mantiveram
beacons, e o D1 antigo continuou sem descobrir o gateway 01, enquanto o novo
D1 recebeu anúncios e respostas dos dois. Isolando os gateways pelo reset:

- Com gateway 01 disponível e 02 em reset, o novo D1 selecionou 01 e registrou
  25 respostas de 25 sondagens. O D1 antigo não recebeu anúncio 01.
- Com gateway 02 disponível e 01 em reset, o D1 antigo selecionou 02 e
  registrou 24/24 respostas; o novo D1 também manteve comunicação com 02.
- Com 01 e 02 ativos, o D1 antigo recebeu 25/25 respostas de 01 e 24/24 de 02
  na janela registrada, selecionou 01 e não alternou. Assim, a falha que parecia
  acompanhar sempre o gateway 01 não se reproduziu nesse ciclo controlado.

O resultado inicial do D1 antigo pode depender de uma condição transitória, mas
este teste não a identifica. A comparação controlada conclui que ambos os D1
podem descobrir e responder aos dois gateways na bancada; não identifica a
causa do comportamento intermitente anterior. A próxima investigação deve
repetir reinícios de ambos os gateways e do D1 antigo mantendo as placas imóveis,
registrando logs desde o boot e comparando a estabilidade da recepção.

### Fase 1 — identidade e compatibilidade de rádio

**Hardware:** os dois ESP32 gateways e um D1 mini folha.

**Implementação:**

- definir IDs lógicos únicos e persistentes para os dois gateways e identidade
  estável para nodes;
- especificar tamanho, versão e campos das mensagens de anúncio e controle;
- confirmar a API de recepção ESP-NOW em cada core e se o callback do ESP32
  fornece RSSI da mensagem recebida;
- verificar explicitamente a limitação do callback ESP-NOW usado no ESP8266:
  se ele não expuser RSSI do quadro, comparar opções suportadas antes de
  prometer seleção exata pelo sinal no Wemos D1 mini;
- fazer um firmware de bancada que apenas recebe anúncios e registra MAC,
  canal, versão e RSSI, sem modificar o fluxo FDRS em produção;
- validar comprimento de pacote e capacidade do ESP-NOW peer table nas versões
  de core efetivamente fixadas.

**Testes:**

1. Os dois gateways anunciam IDs diferentes e estáveis após vários reboots.
2. O D1 mini recebe os anúncios repetidamente, sem crash ou watchdog reset.
3. Variar a distância/atenuação e comparar RSSI com a mudança física observada.
4. Repetir a recepção com ESP32 e D1 mini para confirmar os metadados
   disponíveis em ambas as plataformas.

**Aceitação para avançar:** identidade não colide e está documentado como obter
uma medida comparável de qualidade do enlace no Wemos D1 mini. A implementação
confirmou por assinatura do core que os callbacks atuais não entregam RSSI, mas a
compatibilidade de rádio ainda requer execução física dos testes acima. Não
anunciar seleção exata pelo maior RSSI no D1 mini até definir e validar uma
alternativa suportada. Opções a avaliar são uma API documentada de recepção,
medição de sucesso/tempo de ACK ou migração dos nodes para uma placa cuja API
exponha RSSI. A PR 5 depende do resultado de bancada e da decisão dessa métrica.

### Fase 2 — descoberta e seleção direta, sem mesh

**Hardware:** dois ESP32 gateways, ambos no canal 1, e um D1 mini sensor.

**Implementação:**

- adicionar anúncio versionado aos gateways;
- no D1 mini, coletar vários anúncios numa janela de descoberta e manter uma
  tabela pequena de candidatos;
- filtrar várias amostras RSSI (mediana ou método simples equivalente);
- escolher o gateway direto de maior RSSI;
- confirmar por mensagem unicast e só então configurar/registrar o transporte
  FDRS para esse gateway;
- durante essa fase, manter opção de build ou modo de fallback ao gateway fixo.

**Testes:**

1. Ambos os gateways próximos: o node escolhe o de sinal medido mais forte.
2. Atenuar/deslocar o gateway atual: após a janela de descoberta, escolhe o
   outro.
3. Sinais próximos: várias execuções não provocam alternância a cada anúncio.
4. Gateway incompatível (versão/rede diferente) é ignorado.
5. Gateway desligado antes da confirmação: não persiste a seleção inválida.
6. Comparar tempo de descoberta e sucesso de envio com o baseline da Fase 0.

**Aceitação para avançar:** seleção reproduzível do melhor gateway diretamente
visível, confirmação unicast obrigatória e nenhuma regressão persistente no
envio das leituras.

### Fase 3 — persistência e recuperação da associação direta

**Hardware:** mesma bancada da Fase 2.

**Implementação:**

- persistir somente a identidade/endereço/canal da seleção confirmada;
- versionar o registro salvo e validar checksum/magic antes de utilizá-lo;
- no boot, tentar o último gateway por número e duração limitados de tentativas;
- se não confirmar, abrir descoberta e escolher o melhor gateway disponível;
- gravar a nova seleção depois do sucesso, protegendo flash contra escrita
  excessiva;
- não apagar a associação por uma falha transitória isolada.

**Testes:**

1. Reiniciar o node com gateway salvo presente: recupera comunicação sem espera
   pela janela completa de descoberta, se possível.
2. Inicializar node antes dos gateways: descobre e registra quando os gateways
   começam a anunciar.
3. Desligar o gateway salvo: migra ao segundo gateway compatível.
4. Restaurar gateway antigo: histerese evita retorno imediato se o node já
   confirmou outra associação.
5. Interromper energia durante gravação simulada: configuração inválida é
   detectada e ocorre descoberta segura.

**Aceitação para avançar:** reboot e ordem de inicialização não exigem reset ou
reconfiguração manual.

### Fase 4 — identidade de origem e envelope de mensagens

**Hardware:** dois D1 mini sensores, ESP32 gateways e gateway MQTT D1 mini.

**Implementação:**

- definir um envelope versionado com rede, origem, destino, sequência, tipo,
  tamanho e payload FDRS;
- transportar o identificador estável do node independente do ID de leitura;
- implementar limite de tamanho e validação antes de copiar payload;
- integrar o envelope primeiro no caminho direto, sem encaminhadores;
- atualizar o formato UART/MQTT de modo versionado, preservando suporte legado
  durante a migração;
- mapear node + ID de sensor para entidades estáveis no Home Assistant.

**Testes:**

1. Dois nodes usam o mesmo ID de leitura e aparecem como origens distintas.
2. Pacote truncado, tamanho excessivo ou versão desconhecida é descartado.
3. Mensagens duplicadas não geram publicação duplicada quando a política
   deduplicar por sequência.
4. Testar firmware novo com o caminho gateway MQTT e conferir payloads,
   comandos e automações existentes.

**Aceitação para avançar:** a origem permanece identificável ponta a ponta e a
compatibilidade de payload está definida/testada.

### Fase 5 — roteador ESP32 de um salto

**Hardware:** um D1 mini folha fora do alcance do gateway; um ESP32 sempre ligado
como roteador; um ESP32 gateway ESP-NOW; gateway MQTT D1 mini.

**Implementação:**

- dar ao ESP32 roteador papel explícito e ID único;
- anunciar gateway alcançável e próximo salto ao node folha;
- implementar encaminhamento de dados por exatamente um roteador;
- adicionar ACK por salto, timeout e tentativas limitadas;
- incluir sequência, cache finito de duplicatas e TTL/hop-limit;
- manter gateway e roteador no canal 1 durante o MVP;
- não permitir que o Wemos sensor em deep sleep seja usado como roteador.

**Testes:**

1. Confirmar que o node folha não alcança diretamente o gateway, mas ambos
   alcançam o roteador.
2. Enviar dados e confirmar origem, sequência e conteúdo no broker.
3. Desligar o roteador durante transmissão: pacote falha de forma limitada,
   sem travar ou reiniciar o node.
4. Reenviar o mesmo pacote: gateway/roteador não criam leituras duplicadas
   segundo a política definida.
5. Forçar TTL zero e pacote malformado: ambos são descartados.
6. Confirmar que rota direta passa a ser preferida quando o gateway torna-se
   alcançável e a política de seleção assim indicar.

**Aceitação para avançar:** tráfego passa por um salto com origem preservada,
sem loops, tempestade de retransmissão ou bloqueio do loop principal.

### Fase 6 — múltiplos saltos e recuperação de rota

**Hardware:** D1 mini folha, dois ESP32 roteadores e pelo menos um ESP32 gateway.

**Implementação:**

- propagar anúncios de rota com sequência/época do gateway, next-hop, custo,
  saltos e timeout;
- limitar o número máximo de saltos e tamanho das tabelas;
- selecionar caminho válido com regra determinística e histerese;
- detectar next-hop inválido por falhas consecutivas e expirar rotas antigas;
- testar caminho alternativo antes de habilitar mais de dois saltos;
- encaminhar comandos do gateway ao node, incluindo ACK e expiração.

**Testes:**

1. Topologia folha → roteador A → roteador B → gateway entrega telemetria.
2. Desligar A ou B e confirmar expiração e seleção de rota alternativa, quando
   houver caminho redundante.
3. Criar possibilidade de ciclo e verificar que TTL/deduplicação interrompem
   o tráfego.
4. Reiniciar roteador e gateway em ordens diferentes e medir convergência.
5. Enviar comando para node remoto; interromper caminho de retorno e verificar
   erro/expiração visível, sem repetição infinita.
6. Medir taxa de entrega, latência, uso de RAM, peers e ocupação do canal sob
   tráfego representativo.

**Aceitação para avançar:** a mesh recupera-se dentro do tempo definido, respeita
limites de recursos e não mantém rotas inválidas.

### Fase 7 — monitoramento e endurecimento

**Hardware:** topologia completa com nodes folha, gateways ESP32, roteadores
ESP32 e gateway MQTT Wemos D1 mini.

**Implementação:**

- exportar node ID, gateway final, saltos, última recepção e estado de
  disponibilidade;
- adicionar contadores de RSSI, ACK perdido, retransmissões, troca/expiração de
  rota e descarte por TTL/deduplicação;
- definir timeouts de disponibilidade maiores que o intervalo normal de envio e
  compatíveis com deep sleep;
- revisar autenticação, provisionamento, proteção contra replay, tamanhos e
  limites de taxa;
- documentar atualização coordenada de nodes, roteadores e gateways e o caminho
  de rollback.

**Testes:**

1. Gateway MQTT offline: rádio local continua roteando segundo a política
   definida; recuperação MQTT não duplica indevidamente dados.
2. Node desligado: Home Assistant marca somente esse node indisponível.
3. Gateway ESP-NOW desligado: nodes afetados descobrem outro gateway/rota;
   estado do gateway MQTT permanece independente.
4. Interferência e RSSI variável: rotas não oscilam continuamente.
5. Reboot coletivo após falta de energia: a rede converge sem pareamento manual.
6. Mensagens não autorizadas, replay e flood controlado são rejeitados sem
   afetar o restante da mesh.

**Aceitação final:** critérios de disponibilidade, segurança, recuperação,
identidade e carga de rádio são atendidos na instalação piloto.

### Artefatos esperados por fase

Para cada fase, manter no repositório:

- decisão/protocolo ou mudança documentada;
- firmware e configuração de build identificados por commit;
- roteiro do teste de bancada com topologia e posicionamento;
- logs seriais relevantes e payloads MQTT de evidência (sem senhas/chaves);
- tabela de resultado: passou/falhou, defeito encontrado e ação necessária;
- critério explícito de rollback para a versão estável anterior.

Não avançar se o critério da fase não passar; corrigir e repetir apenas os testes
afetados e os testes de regressão do fluxo sensor → Home Assistant.

## 14. Matriz mínima de testes

| Cenário | Resultado esperado |
| --- | --- |
| Um node e um gateway | Descoberta, registro e dados corretos |
| Dois gateways diretos com RSSI diferente | Seleciona o de sinal mais forte após filtrar amostras; se RSSI indisponível, usa a métrica de enlace definida para a plataforma |
| RSSI dos gateways muito próximo | Não alterna continuamente; aplica histerese/desempate |
| Gateway selecionado desligado | Descobre e confirma outro gateway |
| Um roteador entre node e gateway | Dados chegam com origem preservada e `hops` correto |
| Caminhos redundantes e ciclo possível | Sem loop; TTL e deduplicação descartam repetidos |
| Roteador reinicia durante envio | Rota expira e tráfego usa alternativa ou é reportado como falho |
| Gateway reinicia | Nodes refazem descoberta/registro sem reiniciar manualmente |
| MQTT indisponível | Mesh local continua operando conforme capacidade definida |
| Mensagem malformada/não autorizada | É descartada sem travar ou cadastrar o emissor |
| Node em deep sleep | É tratado como folha e não como roteador disponível |
| IDs de sensores repetidos em nodes diferentes | Origem mantém entidades distintas no Home Assistant |

## 15. Critérios de aceitação

- Um node novo encontra gateways autorizados sem depender de um único
  `GTWY_MAC` compilado.
- Entre gateways diretamente visíveis e compatíveis, escolhe o de RSSI recebido
  mais forte quando medição confiável estiver disponível, ou usa a métrica de
  enlace validada e documentada para a plataforma.
- A seleção é confirmada por comunicação unicast antes de ser persistida.
- Após reboot, tenta a última rota válida e redescobre se ela estiver fora do ar.
- Um node sem gateway direto consegue alcançar um gateway por roteador sempre
  ligado.
- Um roteador/gateway indisponível não causa loop nem exige reboot manual dos
  outros dispositivos.
- Nodes não oscilam entre rotas por pequenas mudanças no RSSI.
- Nodes e leituras permanecem identificáveis no MQTT/Home Assistant através de
  gateways e saltos diferentes.
- Dispositivos não autorizados não conseguem se passar por gateway ou inserir
  comandos/dados aceitos pela mesh.
- Limites de memória, peers e filas são respeitados nas placas alvo.

## 16. Premissas acordadas e decisões ainda necessárias

### Premissas acordadas para o plano

- gateways que participam da rede ESP-NOW usam ESP32;
- gateway MQTT separado usa Wemos D1 mini/ESP8266;
- cada gateway ESP-NOW tem seu próprio gateway MQTT, ligado por UART; todos os
  gateways MQTT conectam-se ao mesmo broker;
- sensores/nodes folha usam Wemos D1 mini/ESP8266;
- roteadores do MVP usam ESP32 dedicado, alimentado continuamente;
- todos os rádios usam canal 1 durante o MVP;
- seleção entre gateways diretamente visíveis busca o sinal mais forte, com
  filtragem e histerese;
- validar descoberta direta antes de considerar múltiplos saltos; mesh é uma
  iniciativa posterior e não requisito para a primeira migração.

### Decisões a fechar antes das fases correspondentes

1. Qual identidade global de node e gateway será usada e como será provisionada?
2. Como será autenticada a entrada de um dispositivo novo e como serão
   armazenadas/rotacionadas as chaves?
3. Qual formato MQTT versionado carregará node, gateway, sensor e sequência,
   preservando as automações existentes durante a migração?
4. Como direcionar comandos e OTA ao par gateway correto quando todos assinam
   tópicos no mesmo broker?
5. Como obter RSSI/qualidade comparável no D1 mini ESP8266 e nos ESP32 com os
   cores selecionados?
6. Quais RSSI, histerese e timeout são adequados após testes no local?
7. (Para uma fase futura de mesh) Qual máximo de saltos e comportamento de
   comandos se a rota de retorno desaparecer?

As recomendações deste documento são ponto de partida; números de intervalos,
limiares e capacidade devem ser validados em hardware e no local de instalação.
