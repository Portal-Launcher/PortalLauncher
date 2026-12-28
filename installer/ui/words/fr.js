// French. The installer's words, key for key as words.js; what is left out stays English.
// A no-break space (\u00a0) goes before : ; ? ! and %, as everywhere else in Portal.
"use strict";
(window.WORDS_IN ||= {})["fr"] = {
  app: "Portal",
  minimize: "Réduire",
  close: "Fermer",
  back: "Retour",
  options: "Options",
  otherOptions: "Autres options",
  openPortal: "Ouvrir Portal",
  tryAgain: "Réessayer",
  tryNow: "Essayer maintenant",
  getHelp: "Obtenir de l’aide",
  notNow: "Pas maintenant",
  updateLater: "Mettre à jour plus tard",
  keepPortal: "Garder Portal",
  change: "Changer",
  newest: "Dernière",
  installedTag: "Installée",
  pre: "Préversion",

  // welcome
  welcomeEyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
  welcomeTitle: "Franchissez\nle portail.",
  welcomeLead: "Portal est un launcher gratuit pour Minecraft: Java Edition qui se met à jour tout seul.",
  welcomeMeta: (size) => (size ? `${size} · votre dossier utilisateur · aucun droit d’administrateur requis` : "Votre dossier utilisateur · aucun droit d’administrateur requis"),
  install: "Installer Portal",
  welcomeStats: "Avec un compte Portal, le launcher enregistre des statistiques de jeu pour vous montrer le bilan de votre année. Vous pouvez les désactiver dans les options.",
  whatsSent: "Ce qui est envoyé",

  // options
  optionsEyebrow: (v) => `Portal ${v}`,
  optionsTitle: "Options",
  version: "Version",
  versionNewest: (v) => `${v}, la plus récente`,
  versionPinned: (v) => `${v}, conservée jusqu’à ce que vous choisissiez la plus récente`,
  folder: "Dossier",
  folderFree: (free, need) => (need ? `${free} libres · Portal prend ${need}` : `${free} libres`),
  folderChecking: "Vérification de l’espace disponible",
  autoUpdate: "Mettre à jour automatiquement",
  autoUpdateOn: "Les nouvelles versions s’installent automatiquement quand vous fermez Portal.",
  autoUpdatePinned: (v) => `En pause tant que vous restez en version ${v}.`,
  shortcuts: "Raccourcis",
  desktop: "Bureau",
  desktopShortcut: "Raccourci sur le Bureau",
  startMenuShortcut: "Raccourci dans le menu Démarrer",
  startMenu: "Menu Démarrer",
  launchAfter: "Ouvrir Portal à la fin",
  statistics: "Statistiques de jeu",
  statisticsOn: "Conservées avec votre compte Portal\u00a0: quand et à quoi vous jouez, jamais le tchat, les graines ni les noms de mondes.",
  statisticsOff: "Désactivées dès le départ. Vous pourrez les activer plus tard dans les Paramètres.",

  // versions
  versionsTitle: "Choisir une version",
  versionsEyebrowInstalled: (v) => `Vous avez ${v}`,
  versionsEyebrowNew: (n) => (n ? `Portal · ${N(n)} ${P(n, { one: "version", other: "versions" })}` : "Portal"),
  showPre: "Préversions",
  versionsCount: (n) => `${N(n)} ${P(n, { one: "version", other: "versions" })}`,
  folderEdit: "Saisissez un dossier ou choisissez-en un avec «\u00a0Changer\u00a0»",
  use: (v) => `Utiliser ${v}`,
  changeTo: (v) => `Passer à ${v}`,
  onIt: (v) => `Vous êtes en version ${v}`,
  warnOlder: (v, have) => ({
    head: "Une version plus ancienne peut ne pas lire des données plus récentes",
    body: `Les paramètres et les instances enregistrés par ${have} risquent de ne pas s’ouvrir dans ${v}. Vos mondes sont conservés dans tous les cas.`,
  }),
  warnPinned: (v) => ({
    head: `Portal reste en version ${v}`,
    body: "Il ne se mettra plus à jour tant que vous n’aurez pas choisi de nouveau la version la plus récente. Les anciennes versions ne reçoivent pas de correctifs.",
  }),
  warnPre: {
    head: "Les préversions permettent d’essayer les nouveautés en avance",
    body: "Elles peuvent avoir quelques défauts. Vous pouvez revenir à la dernière version stable à tout moment.",
  },
  versionsEmpty: "Recherche des versions",
  versionsOffline: "Il faut une connexion Internet pour afficher la liste.",

  // working
  doing: {
    install: (v) => `Installation de Portal ${v}`,
    update: (v) => `Mise à jour vers ${v}`,
    version: (v) => `Passage à ${v}`,
    repair: (v) => `Réparation de Portal ${v}`,
    uninstall: () => "Suppression de Portal",
  },
  phase: {
    resolving: "Préparation",
    scanning: "Analyse des fichiers déjà présents",
    scanningRepair: "Vérification de chaque fichier",
    downloading: "Téléchargement",
    verifying: "Vérification des fichiers",
    applying: "Mise en place",
    applyingRemove: "Suppression des fichiers",
    done: "Terminé",
  },
  ofBytes: (a, b) => `${a} sur ${b}`,
  ofFiles: (a, b) => `${N(a)} ${P(a, { one: "fichier", other: "fichiers" })} sur ${N(b)}`,
  filesLeft: (n) => `${N(n)} ${P(n, { one: "fichier restant", other: "fichiers restants" })}`,
  filesLeftWord: (n, total) => `${P(n, { one: "fichier restant", other: "fichiers restants" })} sur ${N(total)}`,
  // the quiet line under the work, until there's something to say
  untouched: {
    install: "Vos autres fichiers et applications ne sont pas touchés.",
    update: "Vos mondes, instances et comptes ne sont pas touchés.",
    version: "Vos mondes, instances et comptes ne sont pas touchés.",
    repair: "Vos mondes, instances et comptes ne sont pas touchés.",
    uninstall: "Vos mondes et instances restent dans votre dossier de données.",
  },
  leftPct: (n) => `Encore ${n}\u00a0%`,
  planFreshLive: (a, b) => `${N(a)} ${P(a, { one: "fichier téléchargé", other: "fichiers téléchargés" })} sur ${N(b)}`,
  planChangedLive: (a, b, keep) => `${N(a)} ${P(a, { one: "fichier modifié téléchargé", other: "fichiers modifiés téléchargés" })} sur ${N(b)}, ${N(keep)} déjà\u00a0à\u00a0jour`,
  speed: (s) => `${s}/s`,
  left: (t) => t,
  planFresh: (n) => `${N(n)} ${P(n, { one: "fichier", other: "fichiers" })} à télécharger`,
  planChanged: (n, keep) => `${N(n)} ${P(n, { one: "fichier", other: "fichiers" })} à télécharger, ${N(keep)} déjà à jour`,
  doneChanged: (n, keep) =>
    `${N(n)} ${P(n, { one: "fichier téléchargé", other: "fichiers téléchargés" })}\u00a0; ${N(keep)} ${P(keep, { one: "était", other: "étaient" })} déjà à jour`,
  planNothing: (keep) => `Les ${N(keep)} fichiers sont déjà à jour`,
  planRepair: "Seuls les fichiers endommagés sont téléchargés à nouveau",
  planRepaired: (n, keep) =>
    n ? `${N(n)} ${P(n, { one: "fichier endommagé téléchargé", other: "fichiers endommagés téléchargés" })} à nouveau, ${N(keep)} intacts` : `Les ${N(keep)} fichiers sont intacts`,
  planRemove: "Raccourcis, fichiers et entrée dans les Paramètres de Windows",
  slow: {
    head: "Connexion lente",
    body: "Laissez tourner. Si vous arrêtez, ce qui est déjà téléchargé est conservé.",
  },
  retrying: (n, of) => ({
    head: "Un fichier est arrivé endommagé",
    body: "Nouveau téléchargement en cours.",
  }),
  cancel: "Annuler",
  stopAsk: "Arrêter maintenant\u00a0?",
  stopSafe: {
    install: "Rien n’est encore installé. Ce qui est déjà téléchargé est conservé pour la prochaine fois.",
    update: (v) => `Portal ${v} reste tel quel.`,
    version: (v) => `Portal ${v} reste tel quel.`,
    repair: () => "Rien n’a encore été modifié.",
  },
  keepGoing: "Continuer",
  stop: "Arrêter",
  stopped: "Arrêté. Rien n’a été modifié.",
  removeNoStop: "La suppression ne peut pas être interrompue en cours de route.",
  waitingFinish: "Finalisation en cours. Cette étape ne peut pas être interrompue.",

  // done
  done: {
    install: { title: "Prêt.", body: (v, o) => `Portal est installé${o.where}. ${o.auto ? "Il se met à jour tout seul." : "Il vous prévient quand une nouvelle version sort."}` },
    update: { title: "Mis à jour.", body: (v, o) => (o.changed ? `${o.changed[0].toUpperCase()}${o.changed.slice(1)}.` : `Portal est en version ${v}.`) },
    version: {
      title: "Version changée.",
      body: (v, o) => (o.pinned ? `Portal est en version ${v} et y reste jusqu’à ce que vous choisissiez de nouveau la plus récente.` : `Portal est en version ${v}, la plus récente.`),
    },
    repair: {
      title: "Réparé.",
      body: (v, o) =>
        `Les ${N(o.files)} fichiers ont été vérifiés et ${N(o.fixed)} ${P(o.fixed, { one: "fichier endommagé a été remplacé", other: "fichiers endommagés ont été remplacés" })}.`,
    },
    repairClean: { title: "Tout va bien.", body: (v, o) => `Les ${N(o.files)} fichiers ont été vérifiés. Rien n’était à réparer.` },
    uninstall: { title: "Supprimé.", body: () => "Portal n’est plus sur ce PC. Vos mondes et instances sont toujours dans votre dossier de données, au cas où vous reviendriez." },
  },
  whereBoth: " avec des raccourcis sur le Bureau et dans le menu Démarrer",
  whereDesktop: " avec un raccourci sur le Bureau",
  whereStart: " avec un raccourci dans le menu Démarrer",
  doneEyebrow: (v, verb, secs) => `Portal ${v} · ${verb} en ${secs}`,
  doneVerb: { install: "installé", update: "mis à jour", version: "version changée", repair: "réparé", repairClean: "vérifié", uninstall: "supprimé" },
  newerAbove: (n) => `${N(n)} ${P(n, { one: "plus récente", other: "plus récentes" })}`,
  olderBelow: (n) => `${N(n)} ${P(n, { one: "plus ancienne", other: "plus anciennes" })}`,
  moreAbove: (n) => `${N(n)} ${P(n, { one: "autre", other: "autres" })}`,
  moreBelow: (n) => `${N(n)} ${P(n, { one: "autre", other: "autres" })}`,
  onlyOne: "Les anciennes versions apparaîtront ici quand il y en aura.",
  lookingUp: "Recherche des versions",
  opening: "Ouverture de Portal",
  openingSay: "Ouverture de Portal. Cette fenêtre se ferme dès qu’il est prêt.",

  // update
  updateEyebrow: (have) => `Mise à jour · vous avez ${have}`,
  updateTitle: (v) => `Portal ${v}`,
  updateLead: (n, size, keep) => `${N(n)} ${P(n, { one: "fichier", other: "fichiers" })} à télécharger, ${size}. ${keep ? `${P(keep, { one: "L’autre est", other: `Les ${N(keep)} autres sont` })} déjà à jour.` : ""}`.trim(),
  noNotes: "Cette version n’a pas de notes.",
  updateLeadWait: "Recherche de ce qui a changé.",
  whatsNew: "Nouveautés",
  allNotes: "Toutes les notes",
  moreNotes: (n) => `+${N(n)} ${P(n, { one: "autre", other: "autres" })}`,
  update: "Mettre à jour",
  runningNote: "Portal est ouvert. La mise à jour se télécharge maintenant et s’installera quand vous le fermerez.",

  // up to date
  currentEyebrow: (v) => `Portal ${v}`,
  currentTitle: "Tout est\nà jour.",
  currentLead: (auto) => `Vous avez la dernière version de Portal. ${auto ? "Les nouvelles versions s’installent automatiquement." : "Portal vous prévient quand il y en a une nouvelle."}`,
  checking: "Recherche de mises à jour",

  // modify
  modifyEyebrow: "Installé",
  modifyTitle: (v) => `Portal ${v}`,
  modifyIn: "Dans",
  choices: {
    update: (v, size) => ({ title: `Mettre à jour vers ${v}`, sub: size ? `Seulement ce qui a changé\u00a0: ${size}.` : "Seulement ce qui a changé." }),
    version: { title: "Changer de version", sub: "Plus récente ou plus ancienne. Seules les différences sont téléchargées." },
    repair: { title: "Réparer", sub: "Vérifie chaque fichier, remplace ceux qui sont endommagés." },
    remove: { title: "Supprimer", sub: "Retire Portal de ce PC. Vos mondes restent." },
  },

  // uninstall
  removeEyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
  removeTitle: "Supprimer Portal\u00a0?",
  removeLead: (v) => `Portal ${v} sera retiré de ce PC, avec ses raccourcis et son entrée dans les Paramètres de Windows.`,
  removeKeep: { head: "Vos mondes, instances et paramètres restent", body: "Ils sont dans votre dossier de données, et vous les retrouverez si vous revenez." },
  keepPortal: "Garder Portal",
  holdRemove: "Maintenir pour supprimer",
  holdHelp: "Maintenez appuyé une seconde pour supprimer Portal.",
  holdAgain: "Supprimer maintenant",
  holdAgainSay: "Cliquez de nouveau pour supprimer Portal.",

  // errors
  offline: {
    title: "Vous êtes hors ligne",
    lead: "Portal ne peut pas accéder à Internet. Rien n’a changé sur ce PC.",
  },
  retryIn: (s) => `Nouvel essai dans ${s} ${P(s, { one: "seconde", other: "secondes" })}`,
  tries: (n) => `${n} ${P(n, { one: "essai", other: "essais" })}`,
  retryNow: "Nouvel essai en cours",
  space: {
    eyebrow: (drive) => `Disque ${drive}`,
    title: "Pas assez de place",
    free: (n) => `${n} libres`,
    need: (n) => `${n} nécessaires`,
    lead: (drive) => `Il n’y a pas assez de place pour Portal sur le disque ${drive}. Libérez-en un peu ou choisissez un autre dossier.`,
    other: "Choisir un autre dossier",
  },
  running: {
    eyebrow: "Portal est ouvert",
    title: "Fermez Portal",
    leadUpdate: "Tout est téléchargé et vérifié. La mise à jour s’installera dès que Portal sera fermé, ou la prochaine fois que vous ouvrirez cet installateur.",
    leadRemove: "La suppression reprendra dès que Portal sera fermé.",
    lead: "L’opération reprendra dès que Portal sera fermé.",
    waiting: "En attente de la fermeture de Portal",
    closed: "Portal s’est fermé. Reprise en cours.",
  },
  failed: {
    title: "Ça n’a pas marché",
    still: (v) => (v ? `Rien n’a changé sur ce PC. Portal ${v} fonctionne toujours.` : "Rien n’a changé sur ce PC."),
    checksum: "Un fichier arrivait endommagé à chaque essai, il n’a donc pas été utilisé.",
    server: "La liste des versions est inaccessible, sur GitHub comme sur portallauncher.com.",
    folder: "Portal n’a pas pu écrire dans ce dossier.",
  },

  // Portal didn’t open. What it was doing comes from the launcher in English (StartupGuard::stage in
  // Application.cpp); each one known is said here in French, as "pendant …" and "il en était encore à …", and one
  // not known yet is left out.
  notOpened: (() => {
    const stages = {
      "reading its settings": "la lecture de ses paramètres",
      "setting up its network": "la configuration du réseau",
      "loading your instances": "le chargement de vos instances",
      "loading your accounts": "le chargement de vos comptes",
      "loading its translations": "le chargement des traductions",
      "looking for Java and the game's libraries": "la recherche de Java et des bibliothèques du jeu",
      "connecting to Discord": "la connexion à Discord",
      "starting friends and play statistics": "le lancement de la liste d’amis et des statistiques de jeu",
      "opening its window": "l’ouverture de sa fenêtre",
      "drawing its window": "l’affichage de sa fenêtre",
    };
    const during = (d) => (stages[d] ? ` pendant ${stages[d]}` : "");
    const at = (np) => (np.startsWith("le ") ? `au ${np.slice(3)}` : `à ${np}`);
    return {
      eyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
      title: "Portal ne s’est pas ouvert",
      stuck: (d) => `Il a cessé de répondre${during(d)}.`,
      crashed: (d) => `Il s’est fermé${during(d)}.`,
      starting: (d) => (stages[d] ? `Une minute plus tard, il en était encore ${at(stages[d])}.` : "Une minute plus tard, il démarrait encore."),
      after: "L’installation elle-même s’est bien passée. Le mode sans échec démarre Portal avec le strict nécessaire.",
      safe: "Ouvrir en mode sans échec",
      help: "Obtenir de l’aide",
      details: "Détails",
      code: (c) => `Code ${c}`,
    };
  })(),

  // sizes and times
  units: ["octets", "Ko", "Mo", "Go", "To"],
  fewSeconds: "encore quelques secondes",
  aboutSeconds: (n) => `encore environ ${n} ${P(n, { one: "seconde", other: "secondes" })}`,
  aboutMinute: "encore environ une minute",
  aboutMinutes: (n) => `encore environ ${n} ${P(n, { one: "minute", other: "minutes" })}`,
  aboutHours: (n) => `encore environ ${n} ${P(n, { one: "heure", other: "heures" })}`,
  took: (s) => (s < 1.5 ? "moins d’une seconde" : s < 90 ? `${Math.round(s)} secondes` : `${Math.round(s / 60)} minutes`),
};
