# Audit de la première version

**Verdict.** Elle utilisait bien l'API RTDM de Xenomai (`rtdm_driver`, `rtdm_dev_register`, `rtdm_task`, verrous), mais ses lectures et écritures ne passaient pas par le chemin temps réel.

| Gravité | Problème | Effet | Correction |
|---|---|---|---|
| Bloquant | `Makefile` : `buzzer_driver.o`, `ultrasound-rtdm.o` ne correspondent pas aux fichiers | la compilation échoue | noms alignés, `M=` à la place de `SUBDIRS=` |
| Bloquant | l'application ouvre `/dev/...` | Xenomai 3 attend `/dev/rtdm/...` | chemin corrigé |
| Critique | `rtdm_task_set_period(..., 0)` pour couper le buzzer | `rtdm_task_wait_period` rend la main aussitôt : boucle à priorité 30, carte figée | attente d'événement |
| Critique | `write` copie `lg` octets dans un tampon de 128 | débordement mémoire noyau | un seul octet copié et validé |
| Critique | `read` copie `lg` octets depuis un tampon de 64 | fuite de mémoire noyau | taille fixe |
| Majeur | seulement `read_nrt` / `write_nrt` | pas d'E/S temps réel | `read_rt` / `write_rt` |
| Majeur | attente active de l'écho (jusqu'à plusieurs secondes) | CPU monopolisé | interruption + délai de 30 ms |
| Majeur | `gpio_direction_*` à chaque mesure | non sûr en temps réel | registres GPIO |
| Majeur | erreur capteur `-1` traitée comme « ≤ 15 cm » | fausse alerte DANGER | état d'erreur distinct |
| Moyen | pas de thread temps réel dans l'application | période non garantie | `SCHED_FIFO`, échéances absolues |
| Moyen | `rtdm_dev_register` non vérifié, tâche détruite après libération du GPIO | plantage possible | gestion d'erreurs et ordre corrigés |
| Mineur | le README citait des noms de fichiers inexistants | guide inutilisable | README réécrit |
