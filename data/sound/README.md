# 스킬 소리

1.0 개발판의 주문, 활, 석궁, 주입 잔류물, 지대, 정신력 젬, 회오리바람, 장비로 얻는 스킬, 많이 쓰는 새 스킬에서 나는 소리 97종(파일 247개)이다. [결정 517](../../docs/검토/2026-12-22-원작-연출-대조.md#sound-517)에 따라 Path of Exile 2 소리의 길이, 층의 순서, 저음과 고음의 균형만 참고해 처음부터 새로 만들었다. 원작의 음원은 들어 있지 않다.

소리는 GPT-6.3 Astra가 원작과 번갈아 들으며 설계했다. 깃발, 징표, 공물, 순풍, 파편 탄환의 아홉 종(`banner_*`, `mark_*`, `offering_*`, `tailwind`, `fragment_*`)은 Claude Opus가 초안을 쓰고 Astra가 들으며 고쳤다([결정 551](../../docs/검토/2026-12-22-원작-연출-대조.md#equipment-show)). 재료는 [sfx-skill](https://github.com/owoevan-dev/sfx-skill)의 합성과 아래의 CC0 녹음이다. 얼음 침(`cast_darts`)과 주입 잔류물이 생기고 줍는 소리(`remnant_*`, `collect_*`)는 [따로 만들었고](#made-elsewhere), 화염과 번개의 잔류물 소리에는 AI 생성음이 섞여 있다.

## 파일

- `cues.json`: 소리마다 들리는 거리, 줄일 양, 재생마다 흔들 높낮이, 반복 여부, 따를 음량 설정을 적은 표다. 무기와 무기 스킬에서 나는 소리는 `"slider": "effects"`로 게임의 효과음 음량을 따르고, 적지 않으면 마법 음량을 따른다. 개발판의 소리 폼을 이 표로 만든다. 순서는 `plugin/src/core/SoundCues.h`와 같아야 한다.
- `<id>_<번호>.wav`: 44.1kHz 16비트 모노다. 번호가 여럿이면 게임이 그중 하나를 골라 재생한다.

크기만 바꾸려면 `cues.json`의 `attenuationDb`를 고치고 개발판을 다시 만든다. 게임에 있는 소리나 다른 녹음으로 바꾸려면 같은 이름의 WAV를 바꿔 넣는다. DLL은 고치지 않아도 된다.

## 다시 만들기

sfx-skill 0.5.2와 그 도구가 받는 FSD50K의 CC0 녹음 라이브러리가 필요하다. `$sfx`는 그 스킬의 `scripts` 폴더, `$work`는 저장소 밖의 빈 폴더다. 같은 버전으로 만들면 129개가 같은 파일로 나온다. [따로 만든 128개](#made-elsewhere)는 건드리지 않는다.

```powershell
python tools/sound/build_sounds.py $sfx "$work/project.json"
python "$sfx/sfx.py" render "$work/project.json" --output "$work/render"
python tools/sound/deliver.py $sfx "$work/project.json" "$work/render" data/sound
```

`render` 폴더의 `audition.html`을 브라우저로 열면 모두 들어 볼 수 있다.

<a id="made-elsewhere"></a>
## 따로 만든 소리

[결정 536](../../docs/검토/2026-12-22-원작-연출-대조.md#sound-536)에 따라 열다섯 파일은 게임 영상에 맞춰 Claude Opus가 설계했다. 사용자가 일곱은 영상과 함께 들었고 여덟은 아직 듣지 않았다. 소리마다의 답은 그 문서에 있다.

| 파일 | 재료 |
|---|---|
| `cast_darts_1~3.wav`, `remnant_cold_1~2.wav`, `collect_cold_1~2.wav` | sfx-skill의 합성과 CC0 녹음 |
| `remnant_fire_1~2.wav`, `remnant_lightning_1~2.wav`, `collect_fire_1~2.wav`, `collect_lightning_1~2.wav` | 위와 같은 재료에 ElevenLabs의 생성음(`eleven_text_to_sound_v3`)을 섞음 |

생성음을 섞은 여덟 파일에는 [ElevenLabs의 효과음 약관](https://elevenlabs.io/sound-effects-terms)(Exhibit 4, 2026-12-18 개정)이 걸린다. 다른 재료와 합친 것만 게임에 쓸 수 있고, 생성음을 낱개 파일이나 효과음 모음으로 배포할 수 없다. 섞기 전의 생성음은 저장소와 배포본에 넣지 않는다.

이 열다섯은 저장소의 스크립트로 다시 만들 수 없다. 설계와 섞은 순서는 `G:\skyrim-build\opus-sfx-lab\handoff`에 있다. 밖에서 만든 44.1kHz 모노 WAV는 다음 명령으로 크기를 맞춰 넣는다. 같은 파일을 넣으면 같은 결과가 나온다.

다른 소리의 파일은 −11 LUFS이고 `cues.json`이 일부를 줄여 재생한다. 얼음 침은 그대로 −11에 맞췄다. 잔류물 소리는 5dB 줄여 재생하던 것이라 파일을 −16에 맞추고 `attenuationDb`를 뺐다. 들리는 크기는 같고, 튀는 정점을 누르지 않아도 된다. 회오리바람 여섯 종도 `attenuationDb`를 쓰지 않는다. 게임에서 작게 들려 [파일을 키웠고](../../docs/검토/2026-12-22-원작-연출-대조.md#cyclone-loud), 크기는 `tools/sound/build_sounds.py`의 `trim`으로 정한다.

```powershell
python tools/sound/import_wav.py $sfx data/sound -11 "$work/cast_darts_1.wav"
python tools/sound/import_wav.py $sfx data/sound -16 "$work/collect_fire_1.wav"
```

<a id="new-skills"></a>
### 많이 쓰는 새 스킬의 소리

[잠정 581](../../docs/검토/2026-12-30-인기-스킬-연출.md)에 따라 43종 113개를 만들었다. 표의 셋째와 넷째 줄 16종과 `evis_end`는 조건이 맞을 때만 나는 소리다. 사용자는 아직 듣지 않았다.

| 파일 | 만든 쪽 | 재료 |
|---|---|---|
| `eviscerate_1~4.wav`, `rend_dash_1~3.wav`, `whirling_daggers_1~3.wav`, `blood_burst_1~4.wav`, `engage_riposte_1~2.wav`, `sand_loop_1.wav`, `leap_launch_1~3.wav`, `leap_land_1~3.wav`, `barrage_ready_1~2.wav`, `snipe_ready_1~2.wav`, `ice_mark_burst_1~3.wav`, `frost_pulse_1~3.wav`, `frost_bomb_1~3.wav` | GPT-6.3 Astra. 18개는 다른 Astra가 듣고 다시 만듦 | sfx-skill의 합성과 CC0 녹음 |
| `sand_burst_1~2.wav`, `shock_awe_1~2.wav`, `smoke_screen_1~2.wav`, `eclipse_1~2.wav`, `intimidate_1~2.wav`, `gas_burst_1~3.wav`, `snipe_burst_1~3.wav`, `curse_weakness_1~2.wav`, `curse_despair_1~2.wav`, `wind_dance_1~3.wav`, `ghost_dance_1~2.wav` | Claude Opus. 17개는 GPT-6.3 Astra가 듣고 다시 섞음 | 위와 같은 재료에 ElevenLabs의 생성음(`eleven_text_to_sound_v3`)을 섞음 |
| `evis_open_1~3.wav`, `evis_finish_1~3.wav`, `shadow_strike_1~3.wav`, `echo_strike_1~3.wav`, `vine_bind_1~3.wav`, `infernal_cry_1~2.wav`, `blade_burst_1~3.wav` | GPT-6.3 Astra | sfx-skill의 합성과 CC0 녹음 |
| `charge_spend_1~3.wav`, `infuse_spend_1~3.wav`, `glory_ready_1~2.wav`, `parry_open_1~2.wav`, `armour_break_1~3.wav`, `comet_fall_1~2.wav`, `collect_mana_1~3.wav`, `mana_tempest_1~2.wav`, `avatar_rise_1~2.wav` | Claude Opus. 17개는 GPT-6.3 Astra가 듣고 고침 | 위와 같은 재료에 ElevenLabs의 생성음(`eleven_text_to_sound_v3`)을 섞음 |
| `evis_end_1~3.wav` | Claude Opus. 내장 적출의 연타가 끝나 칼을 거둘 때. 1번은 GPT-6.3 Astra가 듣고 뒤늦은 쇳소리를 줄였다 | sfx-skill의 합성과 CC0 녹음 |
| `knife_throw_1~3.wav` | GPT-6.3 Astra. Claude Opus가 만든 것을 듣고 칼날이 날아가는 소리를 살렸다. 천상의 단도를 던질 때 | sfx-skill의 합성과 CC0 녹음 |
| `frost_hit_1~4.wav` | GPT-6.3 Astra. 냉기 투사체가 맞을 때. Claude Opus가 높은 울림을 줄이고 얼음 밟는 소리를 받쳤다 | sfx-skill의 합성과 CC0 녹음 |

생성음을 섞은 47개에는 위의 ElevenLabs 약관이 똑같이 걸린다. 설계와 섞은 순서는 `G:\skyrim-build\SkyrimPoE\gems81\sfx`에 있고, 그 폴더의 `put.py`, `put2.py`, `put3.py`가 크기를 맞춰 넣는다. 듣고 다시 만든 35개는 `astra_v3`과 `astra_v4`에 있다. 파일은 −11 LUFS가 기준이다. 정점이 센 것은 −12나 −13으로 낮췄다. 듣고 다시 만든 것은 자주 나는 정도에 맞춰 −11~−15.5로 했고, 회피할 때마다 나는 `wind_dance`는 −17, 몇 초마다 나는 `ghost_dance`는 −20이다. 반복하는 `sand_loop`는 −17이다. `frost_pulse`는 1초마다 나므로 `attenuationDb`로 6dB 줄인다.

## 녹음 출처

녹음은 모두 CC0-1.0이라 표시할 의무는 없지만 만든 사람을 적어 둔다. 번호를 누르면 원본 페이지가 열린다.

| Freesound | 제목 | 제작자 |
|---|---|---|
| [10418](https://freesound.org/s/10418/) | rustle.paper\_Tear\_1.aif | batchku |
| [30934](https://freesound.org/s/30934/) | mud of jungle footsteps by paul.wav | aust\_paul |
| [33943](https://freesound.org/s/33943/) | flamewind.wav | scarbelly25 |
| [38244](https://freesound.org/s/38244/) | thunder1.wav | nednednerb |
| [46654](https://freesound.org/s/46654/) | carbine debris.wav | cognito perceptu |
| [50620](https://freesound.org/s/50620/) | metal\_hissing.wav | vibe\_crc |
| [51164](https://freesound.org/s/51164/) | Scissors Cutting Air.wav | RutgerMuller |
| [54961](https://freesound.org/s/54961/) | Breath Human Sci.wav | cidchili |
| [60002](https://freesound.org/s/60002/) | Swoosh 15 Windy | qubodup |
| [60004](https://freesound.org/s/60004/) | Fast Sword Swing Sound | qubodup |
| [60007](https://freesound.org/s/60007/) | Swipe Whoosh | qubodup |
| [60013](https://freesound.org/s/60013/) | Clean Whoosh Sound | qubodup |
| [70895](https://freesound.org/s/70895/) | somerset fire 1 | mauxuam |
| [71274](https://freesound.org/s/71274/) | Dull Decompression Punch Impact Explodes 96kHz | qubodup |
| [71507](https://freesound.org/s/71507/) | Gong1.wav | pfeifferc |
| [72189](https://freesound.org/s/72189/) | whip01.wav | snowflakes |
| [75540](https://freesound.org/s/75540/) | swish Bamboo pole w insect net 08.wav | ra\_gun |
| [75541](https://freesound.org/s/75541/) | swish Bamboo pole w insect net 09.wav | ra\_gun |
| [75542](https://freesound.org/s/75542/) | swish Bamboo pole w insect net 10.wav | ra\_gun |
| [75543](https://freesound.org/s/75543/) | swish Bamboo pole w insect net 11.wav | ra\_gun |
| [75544](https://freesound.org/s/75544/) | swish Bamboo pole w insect net 12.wav | ra\_gun |
| [79390](https://freesound.org/s/79390/) | spongesqueezeinsink.wav | j1987 |
| [88470](https://freesound.org/s/88470/) | PapierSablé.wav | davidou |
| [88532](https://freesound.org/s/88532/) | Woosh\_northern87 | northern87 |
| [94185](https://freesound.org/s/94185/) | Explosion.wav | Nbs Dark |
| [97573](https://freesound.org/s/97573/) | Zipper11.wav | egolessdub |
| [104078](https://freesound.org/s/104078/) | Wind Low Short.aif | RutgerMuller |
| [118795](https://freesound.org/s/118795/) | 4\_Knife\_Slash\_D.wav | lmbubec |
| [118799](https://freesound.org/s/118799/) | 8\_Knife\_Slash\_H.wav | lmbubec |
| [119452](https://freesound.org/s/119452/) | Ice Cube Tray Crack.wav | lmbubec |
| [119917](https://freesound.org/s/119917/) | Ice Cubes Dropped in a Glass.aif | ftpalad |
| [121800](https://freesound.org/s/121800/) | gong.WAV | BOSS MUSIC |
| [125063](https://freesound.org/s/125063/) | Velcro.wav | EverydaySounds |
| [126566](https://freesound.org/s/126566/) | firecracker tablet.aif | ikbenraar |
| [127555](https://freesound.org/s/127555/) | Leather.wav | romulofs |
| [133440](https://freesound.org/s/133440/) | cloth\_ripping.wav | reg7783 |
| [135445](https://freesound.org/s/135445/) | ice2.wav | jwb4 |
| [137232](https://freesound.org/s/137232/) | Crayons in pot.wav | xenognosis |
| [140710](https://freesound.org/s/140710/) | rope firecracker | j1987 |
| [140717](https://freesound.org/s/140717/) | Firework Cluster | j1987 |
| [144890](https://freesound.org/s/144890/) | Crack\_of\_branch.wav | Adam\_N |
| [145361](https://freesound.org/s/145361/) | KleAudio\_CrackingBone\_msST.wav | kleanthism |
| [147341](https://freesound.org/s/147341/) | paprika\_crush.wav | fuzzpapi |
| [147583](https://freesound.org/s/147583/) | Far\_Off\_Boom\_Without\_Amplify.wav | CaCtUs2003 |
| [147589](https://freesound.org/s/147589/) | chain drop | satanicupsman |
| [148972](https://freesound.org/s/148972/) | Squelch\_4.wav | Adam\_N |
| [149966](https://freesound.org/s/149966/) | Muffled Distant Explosion | NenadSimic |
| [150359](https://freesound.org/s/150359/) | burning\_wood.flac | Zbylut |
| [155620](https://freesound.org/s/155620/) | IMPACT\_GLASS\_BIG\_WINDOW\_PANE\_SMASH\_HAMMER\_LOUD\_NTG3\_H4N\_20120513.wav | samueljustice00 |
| [156578](https://freesound.org/s/156578/) | Picture frame dropped on wood floor, shatters.wav | SpliceSound |
| [158476](https://freesound.org/s/158476/) | fire burning.mp3 | SoundCollectah |
| [159645](https://freesound.org/s/159645/) | CHAIR,\_WOODEN\_SQUEAKS2.wav | rightpurdy |
| [162889](https://freesound.org/s/162889/) | Big Liquid Gurgle Pour Splash FF201.aif | martinimeniscus |
| [164472](https://freesound.org/s/164472/) | Crack of branch 3.wav | Adam\_N |
| [164561](https://freesound.org/s/164561/) | Clang metallic 2.wav | Adam\_N |
| [164562](https://freesound.org/s/164562/) | Clang metallic 1.wav | Adam\_N |
| [164592](https://freesound.org/s/164592/) | Water splash 3.wav | Adam\_N |
| [164593](https://freesound.org/s/164593/) | Water splash 2.wav | Adam\_N |
| [164595](https://freesound.org/s/164595/) | Water splash 6.wav | Adam\_N |
| [164685](https://freesound.org/s/164685/) | Spray 3.wav | Adam\_N |
| [166510](https://freesound.org/s/166510/) | dirt/gravel footstep 2 | Yoyodaman234 |
| [166952](https://freesound.org/s/166952/) | Drip\_001.wav | jamesabels |
| [166961](https://freesound.org/s/166961/) | Splash\_005.wav | jamesabels |
| [166966](https://freesound.org/s/166966/) | Splash\_002.wav | jamesabels |
| [166967](https://freesound.org/s/166967/) | Splash\_003.wav | jamesabels |
| [167242](https://freesound.org/s/167242/) | fireworkblast.wav | nfrae |
| [169855](https://freesound.org/s/169855/) | Wind Chime (G-003) +.wav | GnoteSoundz |
| [172622](https://freesound.org/s/172622/) | RippingCloth4.wav | FrogPrince79 |
| [172624](https://freesound.org/s/172624/) | RippingCloth2.wav | FrogPrince79 |
| [172626](https://freesound.org/s/172626/) | RippingCloth8.wav | FrogPrince79 |
| [172627](https://freesound.org/s/172627/) | RippingCloth7.wav | FrogPrince79 |
| [172628](https://freesound.org/s/172628/) | RippingCloth6.wav | FrogPrince79 |
| [172629](https://freesound.org/s/172629/) | RippingCloth5.wav | FrogPrince79 |
| [174941](https://freesound.org/s/174941/) | Snapping Carrot.wav | ABouch |
| [175520](https://freesound.org/s/175520/) | knife sharpening.wav | mywhats |
| [178178](https://freesound.org/s/178178/) | Wine glass clink deeper.wav | lmr9 |
| [181580](https://freesound.org/s/181580/) | MatchStrike07.wav | kingsrow |
| [182359](https://freesound.org/s/182359/) | MrM\_Gas\_Steam\_Escape.wav | mrmccormack |
| [183451](https://freesound.org/s/183451/) | Wood Crack 4 | corkscr3w |
| [186747](https://freesound.org/s/186747/) | Splash-eau-goudron2.wav | rombart |
| [186748](https://freesound.org/s/186748/) | Splash-eau-goudron1.wav | rombart |
| [187338](https://freesound.org/s/187338/) | Duct Tape Ripped Off.wav | baidonovan |
| [187381](https://freesound.org/s/187381/) | Foley Snow Footsteps .wav | jamesrodavidson |
| [202018](https://freesound.org/s/202018/) | singing bell hit 1.wav | ryancacophony |
| [202231](https://freesound.org/s/202231/) | hammering or knocking sound | deraj |
| [204110](https://freesound.org/s/204110/) | Rocks in a bucket.wav | Hortilux |
| [210866](https://freesound.org/s/210866/) | Running On Dirt.wav | FocusBay |
| [212143](https://freesound.org/s/212143/) | SPLASH (by blaukreuz) | qubodup |
| [221678](https://freesound.org/s/221678/) | Ripping Clothing | CraigSnedeker |
| [233605](https://freesound.org/s/233605/) | Breaking Glass #3.wav | Agaxly |
| [233606](https://freesound.org/s/233606/) | Breaking Glass #2.wav | Agaxly |
| [233607](https://freesound.org/s/233607/) | Breaking Glass #1.wav | Agaxly |
| [234235](https://freesound.org/s/234235/) | Small Bones Breaking.wav | ProductionNow |
| [234237](https://freesound.org/s/234237/) | Eating Juicy Meat.wav | ProductionNow |
| [234782](https://freesound.org/s/234782/) | Steam/hiss | wubitog |
| [237407](https://freesound.org/s/237407/) | Match Sizzle 02 | squareal |
| [240475](https://freesound.org/s/240475/) | velcro3.wav | Godowan |
| [242721](https://freesound.org/s/242721/) | burning air | sergeeo |
| [244926](https://freesound.org/s/244926/) | fire-whoosh.wav | hnhnh |
| [245199](https://freesound.org/s/245199/) | duct tape unroll 6 | AlaskaRobotics |
| [249706](https://freesound.org/s/249706/) | 3 Egg Shaker Rolls | brunoboselli |
| [249809](https://freesound.org/s/249809/) | Waving Torch.wav | spookymodem |
| [249922](https://freesound.org/s/249922/) | walking fast on stones | hintringer |
| [250842](https://freesound.org/s/250842/) | Leaves\_Sarah Orio.wav | sarah\_orio |
| [255617](https://freesound.org/s/255617/) | Wine Glass Hit E4 | spectral9 |
| [255648](https://freesound.org/s/255648/) | Wine Glass Hit D6 | spectral9 |
| [255652](https://freesound.org/s/255652/) | Wine Glass Hit F#5 | spectral9 |
| [255668](https://freesound.org/s/255668/) | Wine Glass Hit F6 | spectral9 |
| [256953](https://freesound.org/s/256953/) | chisels-on-wood.aiff | Simsym23 |
| [257349](https://freesound.org/s/257349/) | small water drops | arseniiv |
| [259553](https://freesound.org/s/259553/) | small metal object fall  | nicktermer |
| [262634](https://freesound.org/s/262634/) | Ice Crack 2 | j\_p\_higgins |
| [263595](https://freesound.org/s/263595/) | swoosh.wav | PorkMuncher |
| [263810](https://freesound.org/s/263810/) | Crunchy Pine Cones.wav | danloss |
| [267713](https://freesound.org/s/267713/) | Velcro | WeeJee\_vdH |
| [268554](https://freesound.org/s/268554/) | Explosion\_004.mp3 | cydon |
| [268555](https://freesound.org/s/268555/) | Explosion\_003.mp3 | cydon |
| [268557](https://freesound.org/s/268557/) | Explosion\_001.mp3 | cydon |
| [269251](https://freesound.org/s/269251/) | splash water | blukotek |
| [269271](https://freesound.org/s/269271/) | water splash | blukotek |
| [269484](https://freesound.org/s/269484/) | Chopping | editor\_adp |
| [276938](https://freesound.org/s/276938/) | breaking\_glass\_mirror\_Rode\_NTG3.wav | gladkiy |
| [280205](https://freesound.org/s/280205/) | flapping cloth.wav | memuse |
| [319230](https://freesound.org/s/319230/) | Stick Snap 2.wav | worthahep88 |
| [319532](https://freesound.org/s/319532/) | metal-knife-scrape-02.wav | Vehicle |
| [321143](https://freesound.org/s/321143/) | Concrete and Glass breaking in dumpster | rodincoil |
| [321889](https://freesound.org/s/321889/) | Hammer and anvil | Duasun |
| [326802](https://freesound.org/s/326802/) | Sword\_Clash (52).wav | JohnBuhr |
| [327817](https://freesound.org/s/327817/) | wood on wood taps.flac | arseniiv |
| [328611](https://freesound.org/s/328611/) | Glass breaking  | leandrocordeiro |
| [329744](https://freesound.org/s/329744/) | Ice break | humanoide7000 |
| [330963](https://freesound.org/s/330963/) | Bird Flap B 04.wav | Adam\_N |
| [330967](https://freesound.org/s/330967/) | Bird Flap B 05.wav | Adam\_N |
| [332661](https://freesound.org/s/332661/) | big thud.wav | Reitanna |
| [336590](https://freesound.org/s/336590/) | knife sharpen 05.wav | Anthousai |
| [336591](https://freesound.org/s/336591/) | knife sharpen 04.wav | Anthousai |
| [336592](https://freesound.org/s/336592/) | knife sharpen 03.wav | Anthousai |
| [336593](https://freesound.org/s/336593/) | knife sharpen 02.wav | Anthousai |
| [336975](https://freesound.org/s/336975/) | Arrow-3.wav | shnur\_ |
| [336982](https://freesound.org/s/336982/) | Blade-12.wav | shnur\_ |
| [336983](https://freesound.org/s/336983/) | Blade-11.wav | shnur\_ |
| [340293](https://freesound.org/s/340293/) | guitar-twang-muted-a.wav | JoostDev |
| [340493](https://freesound.org/s/340493/) | Steel\_On\_Steel\_Impacts\_Many.wav | mickyman5000 |
| [340510](https://freesound.org/s/340510/) | Steel\_Disk\_Scraping\_Concrete\_Fast\_2.wav | mickyman5000 |
| [340512](https://freesound.org/s/340512/) | Steel\_Disk\_Scraping\_Concrete\_Fast\_1.wav | mickyman5000 |
| [340523](https://freesound.org/s/340523/) | Metallic\_Ringing\_Clicks\_Hits.wav | mickyman5000 |
| [340534](https://freesound.org/s/340534/) | Metallic\_Chain\_Dropping\_Onto\_Wood.wav | mickyman5000 |
| [344403](https://freesound.org/s/344403/) | Knife Swish 1.wav | jawbutch |
| [344408](https://freesound.org/s/344408/) | Knife Swish 2.wav | jawbutch |
| [346692](https://freesound.org/s/346692/) | Body fall\_04.wav | Adam\_N |
| [346693](https://freesound.org/s/346693/) | Body fall\_03.wav | Adam\_N |
| [346694](https://freesound.org/s/346694/) | Body fall\_02.wav | Adam\_N |
| [347648](https://freesound.org/s/347648/) | Glass breaking.wav | fennelliott |
| [348937](https://freesound.org/s/348937/) | Crack #7.wav | Agaxly |
| [352444](https://freesound.org/s/352444/) | Small Velcro, 4x Rips, Fast, Slow | Kinoton |
| [354098](https://freesound.org/s/354098/) | rip of a rotten bough slowly, close up, cracking, H6.wav | Bini\_trns |
| [354102](https://freesound.org/s/354102/) | single small branch snapping, close up, high frequency, H6.wav | Bini\_trns |
| [360942](https://freesound.org/s/360942/) | splat.ogg | gprosser |
| [361030](https://freesound.org/s/361030/) | splat2.ogg | gprosser |
| [363092](https://freesound.org/s/363092/) | Fire Crackle and Flames 002 | FractalStudios |
| [363623](https://freesound.org/s/363623/) | sonidos para el final\_stems\_Click.wav | nitsuga94 |
| [364721](https://freesound.org/s/364721/) | finger-snap-mono-01.wav | newagesoup |
| [364724](https://freesound.org/s/364724/) | finger-snap-stereo-03.wav | newagesoup |
| [364728](https://freesound.org/s/364728/) | finger-snap-stereo-09.wav | newagesoup |
| [365844](https://freesound.org/s/365844/) | Eat\_Slime\_01.wav | niittymaa |
| [368453](https://freesound.org/s/368453/) | LeavesRustling.mp3 | SierraHWills |
| [369073](https://freesound.org/s/369073/) | VSH-04-fist-thump-concrete wall-short.wav | newagesoup |
| [369088](https://freesound.org/s/369088/) | VSH-30-hand-slap-metal pipe-short.wav | newagesoup |
| [369092](https://freesound.org/s/369092/) | VSH-48-plastic-crack-bright-slam-short.wav | newagesoup |
| [369109](https://freesound.org/s/369109/) | VSH-14-fist-slam-concrete wall-short.wav | newagesoup |
| [369111](https://freesound.org/s/369111/) | VSH-12-fist-thump-metal pipe-short.wav | newagesoup |
| [369112](https://freesound.org/s/369112/) | VSH-11-fist-thump-metal pipe-short.wav | newagesoup |
| [369119](https://freesound.org/s/369119/) | VSH-20-fist-thump-metal pipe-short.wav | newagesoup |
| [369120](https://freesound.org/s/369120/) | VSH-19-fist-thump-concrete wall-kick.wav | newagesoup |
| [376837](https://freesound.org/s/376837/) | 13GBernardD\_jiskry.wav | 13GPanska\_Bernard\_David |
| [378568](https://freesound.org/s/378568/) | Glass Breaking | ToxicFilmzSRsounds |
| [378639](https://freesound.org/s/378639/) | fire\_short.wav | 13FPanska\_Kolar\_Jan |
| [380273](https://freesound.org/s/380273/) | Ice Cubes Drop Glass 04.wav | Glitchedtones |
| [381954](https://freesound.org/s/381954/) | Flapping Foley | bbrocer |
| [386111](https://freesound.org/s/386111/) | Anvil - Lokomo 125 kg - Hammer on 3mm steel 1 time | ldezem |
| [386116](https://freesound.org/s/386116/) | Anvil - Lokomo A 100 kg - Forging hot steel 1 time | ldezem |
| [386117](https://freesound.org/s/386117/) | Anvil - Lokomo A 100 kg - Forging hot steel 1 time short | ldezem |
| [386215](https://freesound.org/s/386215/) | Steel - Angle iron drop big | ldezem |
| [386218](https://freesound.org/s/386218/) | Steel - Combination drop short | ldezem |
| [386219](https://freesound.org/s/386219/) | Steel - Drop to forge | ldezem |
| [386220](https://freesound.org/s/386220/) | Steel - Hot steel burning wood | ldezem |
| [386226](https://freesound.org/s/386226/) | Wood - Steel on Wood 1 | ldezem |
| [386379](https://freesound.org/s/386379/) | Torch - Ignite flame on | ldezem |
| [386380](https://freesound.org/s/386380/) | Torch - Ignite flame bang | ldezem |
| [387957](https://freesound.org/s/387957/) | Metal sound 9 (knife unsheathed) | giddster |
| [389170](https://freesound.org/s/389170/) | Fabric Flap.wav | akennedybrewer |
| [389690](https://freesound.org/s/389690/) | Small Knife Whoosh.wav | meggiepie |
| [389793](https://freesound.org/s/389793/) | Breaking Glass Window.wav | krnash |
| [389804](https://freesound.org/s/389804/) | Shattering Glass.wav | krnash |
| [389999](https://freesound.org/s/389999/) | thump- cloth | morganveilleux |
| [390172](https://freesound.org/s/390172/) | A4 Paper Scrunch 170427\_1466.wav | megashroom |
| [390330](https://freesound.org/s/390330/) | Glass Taps 170428\_1484.wav | megashroom |
| [391767](https://freesound.org/s/391767/) | METAL SFX & FOLEY, Fast light metal scrapes on sand paper.wav | Alexbuk |
| [394178](https://freesound.org/s/394178/) | Longbow Release 1.wav | saturdaysoundguy |
| [394185](https://freesound.org/s/394185/) | Arrow  Loose.wav | saturdaysoundguy |
| [394754](https://freesound.org/s/394754/) | Fireplace.wav | jovanovich |
| [394959](https://freesound.org/s/394959/) | thunder boomer\_raw.wav | parabolix |
| [395264](https://freesound.org/s/395264/) | Sword Movement Single 3 | deleted\_user\_6479820 |
| [395265](https://freesound.org/s/395265/) | Sword Movement Single 2 | deleted\_user\_6479820 |
| [395336](https://freesound.org/s/395336/) | Woosh 10 | ihitokage |
| [395341](https://freesound.org/s/395341/) | Woosh 6 | ihitokage |
| [395342](https://freesound.org/s/395342/) | Woosh 7 | ihitokage |
| [395352](https://freesound.org/s/395352/) | Woosh 8 | ihitokage |
| [395353](https://freesound.org/s/395353/) | Woosh 9 | ihitokage |
| [395357](https://freesound.org/s/395357/) | Hand 1 | ihitokage |
| [395368](https://freesound.org/s/395368/) | Swish 5 | ihitokage |
| [397952](https://freesound.org/s/397952/) | Thunder Clap And Rumble | Kinoton |
| [398448](https://freesound.org/s/398448/) | Match Ignite (No Strike) | brachern |
| [400407](https://freesound.org/s/400407/) | oheň\_v\_lese\_v\_noci-flame\_in\_night\_in\_woods.wav | speedyrce |
| [400653](https://freesound.org/s/400653/) | Wood panel small snap crack prise | LampEight |
| [401346](https://freesound.org/s/401346/) | SFX\_Steps\_Gravel\_Run.wav | GiocoSound |
| [402181](https://freesound.org/s/402181/) | Live Swoosh\_09.wav | s-cheremisinov |
| [402188](https://freesound.org/s/402188/) | Live Swoosh\_08.wav | s-cheremisinov |
| [402189](https://freesound.org/s/402189/) | Live Swoosh\_07.wav | s-cheremisinov |
| [402243](https://freesound.org/s/402243/) | Simple Swoosh\_12.wav | s-cheremisinov |
| [402260](https://freesound.org/s/402260/) | Live Swoosh\_30.wav | s-cheremisinov |
| [402262](https://freesound.org/s/402262/) | Live Swoosh\_28.wav | s-cheremisinov |
| [402402](https://freesound.org/s/402402/) | splatter.wav | MattLeschuck |
| [403642](https://freesound.org/s/403642/) | Wood\_Bones\_Break\_Quick\_Dry - 04.wav | LamaMakesMusic |
| [403644](https://freesound.org/s/403644/) | Wood\_Bones\_Break\_Quick\_Dry - 02.wav | LamaMakesMusic |
| [403645](https://freesound.org/s/403645/) | Wood\_Bones\_Break\_Quick\_Dry - 01.wav | LamaMakesMusic |
| [403646](https://freesound.org/s/403646/) | Wood\_Bones\_Break\_Slow\_Juicy - 02.ogg | LamaMakesMusic |
| [404477](https://freesound.org/s/404477/) | Glass Clink.wav | Trainscough5407 |
| [405425](https://freesound.org/s/405425/) | open\_bottle\_gas\_1.wav | joseph.larralde |
| [405431](https://freesound.org/s/405431/) | open\_bottle\_gas\_3.wav | joseph.larralde |
| [405432](https://freesound.org/s/405432/) | open\_bottle\_gas\_2.wav | joseph.larralde |
| [405632](https://freesound.org/s/405632/) | footsteps - ice 03.wav | Anthousai |
| [405633](https://freesound.org/s/405633/) | footsteps - ice 02.wav | Anthousai |
| [405754](https://freesound.org/s/405754/) | sizzle3-water-into-hot-pan.wav | davidh4976 |
| [406071](https://freesound.org/s/406071/) | water - ice - cooler - dropping a chunk of ice into cooler 03.wav | Anthousai |
| [406073](https://freesound.org/s/406073/) | water - ice - cooler - dropping a chunk of ice into cooler 01.wav | Anthousai |
| [406076](https://freesound.org/s/406076/) | water - ice - cooler - dropping a chunk of ice into cooler 06.wav | Anthousai |
| [406250](https://freesound.org/s/406250/) | water - ice - glass cup - shaking ice (low cut at 196hz) 02.wav | Anthousai |
| [407029](https://freesound.org/s/407029/) | Wind\_Arctic\_Storm\_Breeze-021.wav | erothebest |
| [410369](https://freesound.org/s/410369/) | Eerie Wind | BenjaminNelan |
| [411761](https://freesound.org/s/411761/) | Water Bubbles and Gurgles | Jamsponge |
| [412430](https://freesound.org/s/412430/) | Small Knife Slide | 1histori |
| [413854](https://freesound.org/s/413854/) | Ambience - Freezing Rain falling on snow-covered leaves | jaegrover |
| [418274](https://freesound.org/s/418274/) | Fire\_Wood\_Crackle\_Dry.WAV | 29chaza |
| [420061](https://freesound.org/s/420061/) | sand paper.wav | 14FPanskaPavlik\_Filip |
| [420102](https://freesound.org/s/420102/) | 04\_hammering\_into\_the\_anvil.wav | 14F\_Panska\_Dittrichova\_Diana |
| [420869](https://freesound.org/s/420869/) | bubbles in glass cup 2.wav | swordofkings128 |
| [421094](https://freesound.org/s/421094/) | Metal pipe Swing-1.wav | Deathscyp |
| [422630](https://freesound.org/s/422630/) | Steps on snow passing by | Aurelon |
| [422633](https://freesound.org/s/422633/) | Break something (ice/glass/...) | Aurelon |
| [425704](https://freesound.org/s/425704/) | Woosh\_Low\_Short\_01.wav | moogy73 |
| [426317](https://freesound.org/s/426317/) | Knife Sharpen.wav | MTJohnson |
| [427823](https://freesound.org/s/427823/) | Whoosh #1 | Kinoton |
| [431825](https://freesound.org/s/431825/) | Medium distance shotgun 1.wav | moosegravy |
