# Radar de recul temps réel : pilotes RTDM sous Xenomai 3

Deux pilotes noyau **RTDM** (télémètre ultrason et buzzer) et une application temps réel sur Raspberry Pi, avec écran LCD I2C.

> **État du projet.** La logique des pilotes est testée en simulation sur PC (`make test`).
> Les signatures RTDM utilisées ont été relues dans les sources Xenomai `stable/v3.1.x`.
> Cette version **n'a pas encore été compilée contre un noyau Xenomai ni essayée sur la carte**.

## Sommaire
1. [Fonctionnement](#1-fonctionnement)
2. [Matériel et câblage](#2-matériel-et-câblage)
3. [Organisation du code](#3-organisation-du-code)
4. [Tester sans matériel](#4-tester-sans-matériel)
5. [Installer sur Raspberry Pi](#5-installer-sur-raspberry-pi)
6. [Comprendre RTDM](#6-comprendre-rtdm)
7. [Temps réel : les différents OS](#7-temps-réel--les-différents-os)
8. [Dépannage et limites](#8-dépannage-et-limites)
9. [Références](#9-références)

## 1. Fonctionnement

| Distance | Zone | Buzzer (demi-période) |
|---|---|---|
| 70 cm et plus | LIBRE | silence |
| plus de 40 cm, moins de 70 cm | LOIN | 500 ms |
| plus de 15 cm, jusqu'à 40 cm | PROCHE | 200 ms |
| 15 cm et moins | DANGER | 50 ms |

Si le capteur ne répond pas, l'application affiche `ERREUR CAPTEUR` et coupe le buzzer : une panne n'est pas confondue avec un obstacle.

![Architecture](docs/images/architecture.png)

![Séquence d'une mesure](docs/images/sequence.png)

## 2. Matériel et câblage

| Élément | Liaison |
|---|---|
| Raspberry Pi 4 (ou 3, voir `gpio_base`) | |
| Grove Ultrasonic Ranger (un seul fil SIG, 3,2 à 5,2 V) | GPIO16 |
| Grove Buzzer | GPIO5 |
| LCD 16x2 I2C, adresse 0x3E | GPIO2 (SDA), GPIO3 (SCL) |

![Câblage](docs/images/cablage.png)

**Sécurité électrique**
- Les GPIO du Raspberry Pi ne tolèrent que **3,3 V** : alimenter le capteur ultrason en 3,3 V, car son signal suit sa tension.
- Certains LCD ont des résistances de tirage vers 5 V. Mesurer SDA/SCL avant de brancher, ou utiliser un adaptateur de niveaux ou un Grove Base Hat.
- Câbler hors tension.

Le schéma est déduit des broches et adresses du code. Vérifiez qu'il correspond à vos modules.

## 3. Organisation du code

```
src/drivers/radar_sonar.c    pilote RTDM du capteur (IRQ + read_rt)
src/drivers/radar_buzzer.c   pilote RTDM du buzzer (tâche + write_rt)
src/app/radar_app.c          application (thread RT + affichage)
src/include/                 structure partagée, calculs, registres GPIO
sim/                         faux noyau et tests sur PC
docs/                        schémas et audit de la première version
```

## 4. Tester sans matériel

```bash
sudo apt install -y build-essential
make test
```

![Résultat de la simulation](docs/images/simulation.png)

La simulation compile les **vrais fichiers des pilotes** avec de faux services noyau et un temps virtuel. Elle vérifie la logique, **pas** les délais temps réel.

## 5. Installer sur Raspberry Pi

### 5.1 Préparer le noyau
Xenomai 3 exige un noyau Linux **patché** : I-pipe (Xenomai 3.0/3.1, par exemple noyau 4.19) ou Dovetail (3.2 et suivants), avec `CONFIG_XENOMAI=y`. Suivre la documentation officielle (voir références), puis installer les bibliothèques et outils utilisateur dans `/usr/xenomai`.

Vérifications :
```bash
dmesg | grep -i xenomai          # le cœur Cobalt doit être démarré
/usr/xenomai/bin/xeno-config --version
sudo /usr/xenomai/bin/latency    # Ctrl+C pour arrêter
```

### 5.2 Compiler
```bash
# Sur un PC (compilation croisée, noyau 32 bits)
make modules KDIR=~/rpi/linux ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
# Sur le Raspberry Pi
make app
```

### 5.3 Exécuter
```bash
sudo raspi-config nonint do_i2c 0                  # activer l'I2C
sudo insmod src/drivers/radar_sonar.ko             # Pi 3 : ajouter gpio_base=0x3f200000
sudo insmod src/drivers/radar_buzzer.ko            # idem
ls /dev/rtdm/radar_*
cat /proc/xenomai/irq                              # l'IRQ radar_sonar doit apparaître
sudo ./build/radar_app                             # Ctrl+C pour quitter
sudo rmmod radar_buzzer radar_sonar
```
Sortie attendue (format) :
```
Dist: 55.0 cm      LOIN       gigue=... us (max ...)
```

### 5.4 Plan de validation à remplir sur la carte

| Essai | Attendu | Résultat |
|---|---|---|
| Objet à 10, 30, 55, 120 cm | zones DANGER, PROCHE, LOIN, LIBRE (mesurer à la règle) | à faire |
| Capteur débranché (hors tension) puis lancement | `ERREUR CAPTEUR`, pas de blocage | à faire |
| `Ctrl+C` pendant un bip | le buzzer se tait | à faire |
| Charge CPU (`stress-ng --cpu 4`) | relever la gigue maximale | à faire |
| `cat /proc/xenomai/sched/stat` | peu de changements de mode pour le thread RT | à faire |

## 6. Comprendre RTDM

**RTDM** (*Real-Time Driver Model*) est l'interface standard de Xenomai pour écrire des pilotes temps réel. L'application garde les appels POSIX (`open`, `read`, `write`, `ioctl`) ; le pilote utilise des services noyau temps réel.

![Les couches RTDM](docs/images/couches.png)

### Mode primaire et mode secondaire
Un thread Xenomai peut s'exécuter :
- en **mode primaire** : ordonnancé par Cobalt, latence bornée ;
- en **mode secondaire** : ordonnancé par Linux.

S'il appelle un service Linux (`printf`, I2C standard...), il passe en mode secondaire et perd ses garanties. C'est pourquoi l'affichage est dans un thread séparé. Côté pilote, `read_rt`/`write_rt` servent le mode primaire ; `open`/`close` sont appelés en mode secondaire.

### Services utilisés ici

| Besoin | Service RTDM | À ne pas utiliser en temps réel |
|---|---|---|
| Interruption | `rtdm_irq_request` | `request_irq` |
| Attendre un événement | `rtdm_event_timedwait` | boucle d'attente active |
| Tâche périodique ou bip | `rtdm_task_init` | `kthread`, `msleep` |
| Exclusion mutuelle | `rtdm_mutex_t`, `rtdm_lock_t` | `mutex`, `spin_lock` Linux |
| Horloge | `rtdm_clock_read_monotonic` | `ktime_get` |
| Copie utilisateur | `rtdm_safe_copy_to_user` | copie sans contrôle de taille |

### Vie d'un pilote
1. `insmod` : réserver le GPIO, créer les objets, puis `rtdm_dev_register`.
2. Le périphérique apparaît dans `/dev/rtdm/<label>`.
3. La bibliothèque Cobalt redirige `open`/`read`/`write` vers le pilote.
4. `rmmod` : désenregistrer d'abord, puis détruire les objets et libérer le GPIO.

### Pourquoi accéder aux registres GPIO
Le capteur partage un fil pour l'émission et l'écho : il faut changer le sens de la broche à chaque mesure. Sur Raspberry Pi, `gpio_direction_input()` passe par *pinctrl*, qui utilise un mutex Linux. Le pilote écrit donc directement les registres `GPFSEL`, `GPSET`, `GPCLR` et `GPLEV`.

## 7. Temps réel : les différents OS

Un système temps réel n'est pas « rapide » : il répond **dans un délai garanti**. *Temps réel dur* : un dépassement est une panne. *Mou* : il dégrade le service.

![Comparaison](docs/images/os.png)

| | Linux standard | Linux PREEMPT_RT | Xenomai 3 + RTDM | FreeRTOS |
|---|---|---|---|---|
| Objectif | débit et équité | Linux à latence réduite | latence bornée à côté de Linux | petit noyau temps réel |
| Cible | PC, serveur | PC, SBC | SBC, industriel | microcontrôleur |
| Pilotes temps réel | API Linux | API Linux | API RTDM séparée | code direct ou HAL |
| Écosystème Linux | complet | complet | complet, hors chemin temps réel | non |
| Mise en œuvre | simple | modérée | noyau patché | simple |

PREEMPT_RT est intégré au noyau Linux principal depuis la version 6.12. Xenomai 4 (cœur EVL) utilise un autre modèle de pilotes : ce code vise **Xenomai 3**.

## 8. Dépannage et limites

| Symptôme | Cause probable |
|---|---|
| `open` : *No such file or directory* | module non chargé, ou mauvais chemin (`/dev/rtdm/`) |
| `insmod` : *Unknown symbol rtdm_...* | noyau sans Xenomai, ou module compilé pour un autre noyau |
| Toujours `ERREUR CAPTEUR` | câblage, `gpio_base`, ou IRQ GPIO non prise en charge par le patch |
| Système figé | débrancher, puis retirer le chargement automatique des modules |

**Limites connues**
- L'écriture directe de `GPFSEL` partage un registre avec d'autres broches : ne pas reconfigurer les GPIO 10 à 19 pendant l'exécution.
- L'adresse des registres est passée en paramètre ; elle n'est pas lue dans le *device tree*.
- Le Raspberry Pi 5 n'est pas pris en charge (contrôleur GPIO différent).
- La vitesse du son est fixée à 343 m/s (environ 20 °C).

## 9. Références
- [Xenomai 3, interface pilote RTDM](https://doc.xenomai.org/v3/html/xeno3prm/driver_8h.html)
- [Sources Xenomai (miroir CI)](https://github.com/xenomai-ci/xenomai)
- [Exemple de pilote GPIO RTDM](https://github.com/mhaberler/gpio-irq-rtdm)
- [Grove Ultrasonic Ranger](https://wiki.seeedstudio.com/Grove-Ultrasonic_Ranger/)
- [Grove LCD RGB Backlight](https://wiki.seeedstudio.com/Grove-LCD_RGB_Backlight/)
- [BCM2711 ARM Peripherals](https://datasheets.raspberrypi.com/bcm2711/bcm2711-peripherals.pdf)

## Auteur
Nidhal SFAXI. Projet réalisé à partir des travaux du cours *Architecture temps réel pour l'embarqué* (INSA Hauts-de-France, 2024-2025). Licence GPL-2.0.
