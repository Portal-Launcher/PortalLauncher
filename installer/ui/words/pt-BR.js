// Portuguese (Brazil). The installer's words, key for key as words.js; what is left out stays English.
"use strict";
(window.WORDS_IN ||= {})["pt-BR"] = {
  app: "Portal",
  minimize: "Minimizar",
  close: "Fechar",
  back: "Voltar",
  options: "Opções",
  otherOptions: "Outras opções",
  openPortal: "Abrir o Portal",
  tryAgain: "Tentar de novo",
  tryNow: "Tentar agora",
  getHelp: "Buscar ajuda",
  notNow: "Agora não",
  updateLater: "Atualizar depois",
  keepPortal: "Manter o Portal",
  change: "Alterar",
  newest: "Mais recente",
  installedTag: "Instalada",
  pre: "Pré-lançamento",

  // welcome
  welcomeEyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
  welcomeTitle: "Atravesse\no portal.",
  welcomeLead: "O Portal é um launcher gratuito para Minecraft: Java Edition e se mantém atualizado sozinho.",
  welcomeMeta: (size) => (size ? `${size} · sua pasta de usuário · sem precisar de administrador` : "Sua pasta de usuário · sem precisar de administrador"),
  install: "Instalar o Portal",
  welcomeStats: "Com uma conta do Portal, o launcher guarda estatísticas de jogo para mostrar como foi seu ano. Você pode desligá-las em Opções.",
  whatsSent: "O que é enviado",

  // options
  optionsEyebrow: (v) => `Portal ${v}`,
  optionsTitle: "Opções",
  version: "Versão",
  versionNewest: (v) => `${v}, a mais recente`,
  versionPinned: (v) => `${v}, mantida até você escolher a mais recente`,
  folder: "Pasta",
  folderFree: (free, need) => (need ? `${free} livres · o Portal ocupa ${need}` : `${free} livres`),
  folderChecking: "Verificando o espaço disponível",
  autoUpdate: "Atualizar automaticamente",
  autoUpdateOn: "Novas versões se instalam sozinhas quando você fecha o Portal.",
  autoUpdatePinned: (v) => `Pausado enquanto você ficar na ${v}.`,
  shortcuts: "Atalhos",
  desktop: "Área de trabalho",
  desktopShortcut: "Atalho na área de trabalho",
  startMenuShortcut: "Atalho no menu Iniciar",
  startMenu: "Menu Iniciar",
  launchAfter: "Abrir o Portal ao terminar",
  statistics: "Estatísticas de jogo",
  statisticsOn: "Guardadas com a sua conta do Portal: quando e o que você joga, nunca o chat, as sementes ou os nomes dos mundos.",
  statisticsOff: "Desligadas desde o início. Você pode ligá-las depois em Configurações.",

  // versions
  versionsTitle: "Escolher uma versão",
  versionsEyebrowInstalled: (v) => `Você tem a ${v}`,
  versionsEyebrowNew: (n) => (n ? `Portal · ${N(n)} ${P(n, { one: "versão", other: "versões" })}` : "Portal"),
  showPre: "Pré-lançamentos",
  versionsCount: (n) => `${N(n)} ${P(n, { one: "versão", other: "versões" })}`,
  folderEdit: "Digite uma pasta ou escolha uma com Alterar",
  use: (v) => `Usar a ${v}`,
  changeTo: (v) => `Mudar para a ${v}`,
  onIt: (v) => `Você está na ${v}`,
  warnOlder: (v, have) => ({
    head: "Uma versão mais antiga pode não ler dados mais novos",
    body: `Configurações e instâncias salvas pela ${have} podem não abrir na ${v}. Seus mundos ficam guardados de qualquer forma.`,
  }),
  warnPinned: (v) => ({
    head: `O Portal fica na ${v}`,
    body: "Ele não se atualiza até você escolher a mais recente de novo. Versões antigas não recebem correções.",
  }),
  warnPre: {
    head: "Pré-lançamentos servem para testar o que vem por aí",
    body: "Eles podem ter detalhes a acertar. Você pode voltar para a mais recente quando quiser.",
  },
  versionsEmpty: "Procurando as versões",
  versionsOffline: "A lista precisa de internet.",

  // working
  doing: {
    install: (v) => `Instalando o Portal ${v}`,
    update: (v) => `Atualizando para a ${v}`,
    version: (v) => `Mudando para a ${v}`,
    repair: (v) => `Reparando o Portal ${v}`,
    uninstall: () => "Removendo o Portal",
  },
  phase: {
    resolving: "Preparando",
    scanning: "Vendo o que já está instalado",
    scanningRepair: "Verificando cada arquivo",
    downloading: "Baixando",
    verifying: "Verificando os arquivos",
    applying: "Colocando tudo no lugar",
    applyingRemove: "Removendo arquivos",
    done: "Concluído",
  },
  ofBytes: (a, b) => `${a} de ${b}`,
  ofFiles: (a, b) => `${N(a)} de ${N(b)} ${P(b, { one: "arquivo", other: "arquivos" })}`,
  filesLeft: (n) => P(n, { one: `Falta ${N(n)} arquivo`, other: `Faltam ${N(n)} arquivos` }),
  filesLeftWord: (n, total) => `${P(n, { one: "restante", other: "restantes" })} de ${N(total)} ${P(total, { one: "arquivo", other: "arquivos" })}`,
  // the quiet line under the work, until there's something to say
  untouched: {
    install: "Nada muda nos seus outros arquivos e apps.",
    update: "Nada muda nos seus mundos, instâncias e contas.",
    version: "Nada muda nos seus mundos, instâncias e contas.",
    repair: "Nada muda nos seus mundos, instâncias e contas.",
    uninstall: "Seus mundos e instâncias ficam na sua pasta de dados.",
  },
  leftPct: (n) => `Faltam ${n}%`,
  planFreshLive: (a, b) => `${N(a)} de ${N(b)} ${P(b, { one: "arquivo baixado", other: "arquivos baixados" })}`,
  planChangedLive: (a, b, keep) =>
    `${N(a)} de ${N(b)} ${P(b, { one: "arquivo alterado baixado", other: "arquivos alterados baixados" })}, ${N(keep)} já\u00a0${P(keep, { one: "atualizado", other: "atualizados" })}`,
  speed: (s) => `${s}/s`,
  left: (t) => t,
  planFresh: (n) => `${N(n)} ${P(n, { one: "arquivo", other: "arquivos" })} para baixar`,
  planChanged: (n, keep) => `${N(n)} ${P(n, { one: "arquivo", other: "arquivos" })} para baixar, ${N(keep)} já ${P(keep, { one: "atualizado", other: "atualizados" })}`,
  doneChanged: (n, keep) =>
    `${N(n)} ${P(n, { one: "arquivo baixado", other: "arquivos baixados" })}; ${N(keep)} já ${P(keep, { one: "estava atualizado", other: "estavam atualizados" })}`,
  planNothing: (keep) => `Todos os ${N(keep)} arquivos já estão atualizados`,
  planRepair: "Só os arquivos danificados são baixados de novo",
  planRepaired: (n, keep) =>
    n ? `${N(n)} ${P(n, { one: "arquivo danificado baixado", other: "arquivos danificados baixados" })} de novo, ${N(keep)} em ordem` : `Todos os ${N(keep)} arquivos em ordem`,
  planRemove: "Atalhos, arquivos e a entrada em Configurações",
  slow: {
    head: "Conexão lenta",
    body: "Deixe rodando. Se você parar, o que já foi feito fica guardado.",
  },
  retrying: (n, of) => ({
    head: "Um arquivo chegou danificado",
    body: "Baixando de novo.",
  }),
  cancel: "Cancelar",
  stopAsk: "Parar agora?",
  stopSafe: {
    install: "Nada foi instalado ainda. O que foi baixado fica guardado para a próxima vez.",
    update: (v) => `O Portal ${v} continua como está.`,
    version: (v) => `O Portal ${v} continua como está.`,
    repair: () => "Nada foi alterado ainda.",
  },
  keepGoing: "Continuar",
  stop: "Parar",
  stopped: "Parado. Nada foi alterado.",
  removeNoStop: "A remoção não pode ser interrompida no meio.",
  waitingFinish: "Finalizando. Isso não pode ser interrompido no meio.",

  // done
  done: {
    install: { title: "Pronto.", body: (v, o) => `O Portal está instalado${o.where}. ${o.auto ? "Ele se mantém atualizado sozinho." : "Ele avisa quando sai uma versão nova."}` },
    update: { title: "Atualizado.", body: (v, o) => (o.changed ? `${o.changed[0].toUpperCase()}${o.changed.slice(1)}.` : `O Portal está na ${v}.`) },
    version: { title: "Pronto.", body: (v, o) => (o.pinned ? `O Portal está na ${v} e fica nela até você escolher a mais recente de novo.` : `O Portal está na ${v}, a mais recente.`) },
    repair: {
      title: "Reparado.",
      body: (v, o) =>
        `Todos os ${N(o.files)} arquivos verificados e ${N(o.fixed)} ${P(o.fixed, { one: "arquivo danificado substituído", other: "arquivos danificados substituídos" })}.`,
    },
    repairClean: { title: "Tudo certo.", body: (v, o) => `Todos os ${N(o.files)} arquivos verificados. Nada precisou de reparo.` },
    uninstall: { title: "Removido.", body: () => "O Portal não está mais neste PC. Seus mundos e instâncias continuam na sua pasta de dados, caso você volte." },
  },
  whereBoth: " com atalhos na área de trabalho e no menu Iniciar",
  whereDesktop: " com um atalho na área de trabalho",
  whereStart: " com um atalho no menu Iniciar",
  doneEyebrow: (v, verb, secs) => `Portal ${v} · ${verb} em ${secs}`,
  doneVerb: { install: "instalado", update: "atualizado", version: "alterado", repair: "reparado", repairClean: "verificado", uninstall: "removido" },
  newerAbove: (n) => `${N(n)} ${P(n, { one: "mais recente", other: "mais recentes" })}`,
  olderBelow: (n) => `${N(n)} ${P(n, { one: "mais antiga", other: "mais antigas" })}`,
  moreAbove: (n) => `mais ${N(n)}`,
  moreBelow: (n) => `mais ${N(n)}`,
  onlyOne: "As versões mais antigas aparecem aqui quando houver alguma.",
  lookingUp: "Procurando versões",
  opening: "Abrindo o Portal",
  openingSay: "Abrindo o Portal. Esta janela fecha assim que ele abrir.",

  // update
  updateEyebrow: (have) => `Atualização · você tem a ${have}`,
  updateTitle: (v) => `Portal ${v}`,
  updateLead: (n, size, keep) => `${N(n)} ${P(n, { one: "arquivo", other: "arquivos" })} para baixar, ${size}. ${keep ? `Os outros ${N(keep)} já estão atualizados.` : ""}`.trim(),
  noNotes: "Esta versão veio sem notas.",
  updateLeadWait: "Vendo o que mudou.",
  whatsNew: "Novidades",
  allNotes: "Todas as notas",
  moreNotes: (n) => `mais ${N(n)}`,
  update: "Atualizar",
  runningNote: "O Portal está aberto. A atualização é baixada agora e instalada quando você fechar o Portal.",

  // up to date
  currentEyebrow: (v) => `Portal ${v}`,
  currentTitle: "Tudo\natualizado.",
  currentLead: (auto) => `Você tem o Portal mais recente. ${auto ? "As novas versões se instalam sozinhas." : "O Portal avisa quando sair uma nova."}`,
  checking: "Verificando atualizações",

  // modify
  modifyEyebrow: "Instalado",
  modifyTitle: (v) => `Portal ${v}`,
  modifyIn: "Em",
  choices: {
    update: (v, size) => ({ title: `Atualizar para a ${v}`, sub: size ? `Só o que mudou: ${size}.` : "Só o que mudou." }),
    version: { title: "Mudar de versão", sub: "Mais nova ou mais antiga. Só o que é diferente é baixado." },
    repair: { title: "Reparar", sub: "Verifica cada arquivo e substitui os danificados." },
    remove: { title: "Remover", sub: "Tira o Portal deste PC. Seus mundos continuam." },
  },

  // uninstall
  removeEyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
  removeTitle: "Remover o Portal?",
  removeLead: (v) => `Isso tira o Portal ${v} deste PC, com os atalhos e a entrada em Configurações.`,
  removeKeep: { head: "Seus mundos, instâncias e configurações ficam", body: "Tudo continua na sua pasta de dados, caso você volte." },
  keepPortal: "Manter o Portal",
  holdRemove: "Segure para remover",
  holdHelp: "Pressione e segure por um segundo para remover o Portal.",
  holdAgain: "Remover agora",
  holdAgainSay: "Pressione de novo para remover o Portal.",

  // errors
  offline: {
    title: "Você está offline",
    lead: "O Portal não consegue acessar a internet. Nada mudou neste PC.",
  },
  retryIn: (s) => `Tentando de novo em ${s} ${P(s, { one: "segundo", other: "segundos" })}`,
  tries: (n) => `${n} ${P(n, { one: "tentativa", other: "tentativas" })}`,
  retryNow: "Tentando de novo",
  space: {
    eyebrow: (drive) => `Unidade ${drive}`,
    title: "Espaço insuficiente",
    free: (n) => `${n} livres`,
    need: (n) => `${n} necessários`,
    lead: (drive) => `O Portal precisa de mais espaço do que a unidade ${drive} tem. Libere um pouco ou escolha outra pasta.`,
    other: "Escolher outra pasta",
  },
  running: {
    eyebrow: "O Portal está aberto",
    title: "Feche o Portal",
    leadUpdate: "Tudo foi baixado e verificado. A atualização é instalada assim que o Portal fechar, ou na próxima vez que você abrir este instalador.",
    leadRemove: "A remoção continua assim que o Portal fechar.",
    lead: "Isso continua assim que o Portal fechar.",
    waiting: "Aguardando o Portal fechar",
    closed: "O Portal fechou. Continuando.",
  },
  failed: {
    title: "Não deu certo",
    still: (v) => (v ? `Nada mudou neste PC. O Portal ${v} continua funcionando.` : "Nada mudou neste PC."),
    checksum: "Um arquivo chegou danificado várias vezes, então não foi usado.",
    server: "Não foi possível acessar a lista de versões no GitHub nem no portallauncher.com.",
    folder: "O Portal não conseguiu gravar nessa pasta.",
  },

  // Portal didn’t open. What it was doing comes from the launcher in English (StartupGuard::stage in
  // Application.cpp); each one known is said here in Portuguese, as "enquanto …" and as "ainda estava …", and one
  // not known yet is left out.
  notOpened: (() => {
    const stages = {
      "reading its settings": ["lia as configurações", "lendo as configurações"],
      "setting up its network": ["configurava a rede", "configurando a rede"],
      "loading your instances": ["carregava suas instâncias", "carregando suas instâncias"],
      "loading your accounts": ["carregava suas contas", "carregando suas contas"],
      "loading its translations": ["carregava as traduções", "carregando as traduções"],
      "looking for Java and the game's libraries": ["procurava o Java e as bibliotecas do jogo", "procurando o Java e as bibliotecas do jogo"],
      "connecting to Discord": ["se conectava ao Discord", "se conectando ao Discord"],
      "starting friends and play statistics": ["iniciava os amigos e as estatísticas de jogo", "iniciando os amigos e as estatísticas de jogo"],
      "opening its window": ["abria a janela", "abrindo a janela"],
      "drawing its window": ["desenhava a janela", "desenhando a janela"],
    };
    const while_ = (d) => (stages[d] ? ` enquanto ${stages[d][0]}` : "");
    return {
      eyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
      title: "O Portal não abriu",
      stuck: (d) => `Ele parou de responder${while_(d)}.`,
      crashed: (d) => `Ele fechou${while_(d)}.`,
      starting: (d) => `Um minuto depois, ele ainda estava ${stages[d] ? stages[d][1] : "iniciando"}.`,
      after: "A instalação em si deu certo. O modo de segurança inicia o Portal só com o necessário.",
      safe: "Abrir no modo de segurança",
      help: "Buscar ajuda",
      details: "Detalhes",
      code: (c) => `Código ${c}`,
    };
  })(),

  // sizes and times
  units: ["bytes", "KB", "MB", "GB", "TB"],
  fewSeconds: "faltam alguns segundos",
  aboutSeconds: (n) => P(n, { one: `falta cerca de ${n} segundo`, other: `faltam cerca de ${n} segundos` }),
  aboutMinute: "falta cerca de um minuto",
  aboutMinutes: (n) => P(n, { one: `falta cerca de ${n} minuto`, other: `faltam cerca de ${n} minutos` }),
  aboutHours: (n) => P(n, { one: `falta cerca de ${n} hora`, other: `faltam cerca de ${n} horas` }),
  took: (s) => (s < 1.5 ? "menos de um segundo" : s < 90 ? `${Math.round(s)} segundos` : `${Math.round(s / 60)} minutos`),
};
