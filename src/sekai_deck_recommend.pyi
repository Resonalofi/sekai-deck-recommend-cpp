from typing import Optional, Dict, Any, List, Union


class DeckRecommendUserData:
    """
    User data for deck recommendation
    Methods:
        load_from_file(path: str) -> None: Load user data from a local file
        load_from_bytes(data: Union[str, bytes]) -> None: Load user data from string or bytes
    """
    
    def __init__(self) -> None:
        ...
    
    def load_from_file(self, path: str) -> None:
        ...
    
    def load_from_bytes(self, data: Union[str, bytes]) -> None:
        ...


class DeckRecommendCardConfig:
    """
    Card config for a specific rarity
    Attributes:
        disable (bool): Disable this rarity, default is False
        level_max (bool): Always use max level, default is False
        episode_read (bool): Always use read episode, default is False
        canvas (bool): Always use canvas bonus, default is False
        master_rank (int): Use this master rank (0-5; 5 is max), keeps the card as-is when None, default is None
        skill_level (int): Use this skill level (clamped to the rarity max), keeps the card as-is when None, default is None
    """

    disable: Optional[bool]
    level_max: Optional[bool]
    episode_read: Optional[bool]
    canvas: Optional[bool]
    master_rank: Optional[int]
    skill_level: Optional[int]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'DeckRecommendCardConfig':
        ...


class DeckRecommendSingleCardConfig:
    """
    Card config for single card
    Attributes:
        card_id (int): Card ID
        disable (bool): Disable this card, default is False
        level_max (bool): Always use max level, default is False
        episode_read (bool): Always use read episode, default is False
        canvas (bool): Always use canvas bonus, default is False
        master_rank (int): Use this master rank (0-5; 5 is max), keeps the card as-is when None, default is None
        skill_level (int): Use this skill level (clamped to the rarity max), keeps the card as-is when None, default is None
        skill_form (str): Select before_training or after_training independently of trained power, automatic when None
    """

    card_id: int
    disable: Optional[bool]
    level_max: Optional[bool]
    episode_read: Optional[bool]
    canvas: Optional[bool]
    master_rank: Optional[int]
    skill_level: Optional[int]
    skill_form: Optional[str]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'DeckRecommendSingleCardConfig':
        ...


class DeckRecommendGaOptions:
    """
    Genetic algorithm options
    Attributes:
        seed (int): Random seed, leave it None or use -1 for random seed, default is None
        debug (bool): Whether to print debug information, default is False
        max_iter (int): Maximum iterations, default is 1000000
        max_no_improve_iter (int): Maximum iterations without improvement, default is 5
        pop_size (int): Population size, default is 10000
        parent_size (int): Parent size, default is 1000
        elite_size (int): Elite size, default is 0
        crossover_rate (float): Crossover rate, default is 1.0
        base_mutation_rate (float): Base mutation rate, default is 0.1
        no_improve_iter_to_mutation_rate (float): Rate of no improvement iterations to mutation rate (mutation_rate = base_mutation_rate + no_improve_iter * no_improve_iter_to_mutation_rate), default is 0.02
    """
    seed: Optional[int]
    debug: Optional[bool]
    max_iter: Optional[int]
    max_no_improve_iter: Optional[int]
    pop_size: Optional[int]
    parent_size: Optional[int]
    elite_size: Optional[int]
    crossover_rate: Optional[float]
    base_mutation_rate: Optional[float]
    no_improve_iter_to_mutation_rate: Optional[float]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'DeckRecommendGaOptions':
        ...


class DeckRecommendOptions:
    """
    Deck recommend options
    Attributes:
        target (str): Target of the recommendation in ["score", "power", "skill", "bonus"], default is "score"
        algorithm (str): "dfs" for brute force or "ga" for genetic algorithm, default is "ga"
        algorithms (list[str]): run several algorithms and merge their results, overrides algorithm when set
        parallel_algorithms (bool): run the algorithms of `algorithms` in parallel threads instead of one after another, default is False
        region (str): Region in ["jp", "en", "tw", "kr", "cn"]
        user_data (DeckRecommendUserData): User suite data for deck recommendation
        user_data_file_path (str): File path of user suite data json
        user_data_str (str | bytes): String or bytes of user suite data json
        live_type (str): Live type in ["multi", "solo", "auto", "challenge", "challenge_auto", "mysekai"]
        music_id (int): Music ID
        music_diff (str): Music difficulty in ["easy", "normal", "hard", "expert", "master", "append"]
        event_id (int): Event ID. With no event selectors, the score target optimizes live score; real and simulated events optimize event PT.
        event_me_unit (str): Memory-event simulation: all attributes +25%, native unit characters +75% total before master-rank bonuses. Marathon only, mutually exclusive with other event selectors.
        event_attr (str): Attribute of unit-attr-specificed recommendation, only available when event_id is None. In ["mysterious", "cute", "cool", "pure", "happy"]
        event_unit (str): Unit of unit-attr-specificed recommendation, only available when event_id is None. In ["light_sound", "idol", "street", "theme_park", "school_refusal", "piapro"]
        event_type (str): Event type of unit-attr-specificed/no-event recommendation, only available when event_id is None. In ["marathon", "cheerful_carnival"]
        world_bloom_event_turn (int): World bloom event turn, only available when event_id is None, In [1, 2, 3]
        world_bloom_event_group (int): WL3 simulation group, required when world_bloom_event_turn is 3, In [1, 2, 3, 4, 5]
        world_bloom_character_id (int): World bloom character ID, only required when event is world bloom
        challenge_live_character_id (int): Challenge live character ID, only required when live is challenge live
        limit (int): Limit of returned decks, default is 10. No guarantee to return this number of decks if not enough cards
        member (int): Number of members. If omitted, challenge live uses uploaded character ranks 1/13/18/22 to select 2/3/4/5 cards; other lives use 5. An explicit value takes precedence.
        timeout_ms (int): Timeout in milliseconds, default is None
        rarity_1_config (DeckRecommendCardConfig): Card config for rarity 1
        rarity_2_config (DeckRecommendCardConfig): Card config for rarity 2
        rarity_3_config (DeckRecommendCardConfig): Card config for rarity 3
        rarity_birthday_config (DeckRecommendCardConfig): Card config for birthday cards
        rarity_4_config (DeckRecommendCardConfig): Card config for rarity 4
        single_card_configs (List[DeckRecommendSingleCardConfig]): Card config for single cards that will override rarity configs.
        filter_other_unit (bool): Whether to filter out other units for banner event, default is False
        fixed_cards (List[int]): List of card IDs that always included in the deck, default is None
        fixed_characters (List[int]): List of character IDs that always included in the deck (first is always leader), cannot used in challenge live, cannot used with fixed_cards together, default is None
        own_all_bonus_cards (bool): Treat all bonus cards (bonusRate > 0) of the event as owned, adding virtual cards to the pool, default is False
        bonus_card_attr (str): Restrict own_all_bonus_cards additions to this attribute; does not filter existing owned cards.
        bonus_card_unit (str): Restrict own_all_bonus_cards additions to this unit, including associated virtual singers; does not filter existing owned cards.
        bonus_card_config (DeckRecommendCardConfig): Card config applied to every bonus card when own_all_bonus_cards is set (entries in single_card_configs take precedence), default is level_max/episode_read only; WL support keeps actual master rank and skill level
        target_bonus_list (List[int]): List of target event bonus, required when target is "bonus". For WorldLink final chapters, leader-only bonuses count for the first card (the leader) of each deck
        skill_reference_choose_strategy (str): Strategy for bfes skill reference choose in ["average", "max", "min"], default is "average"
        keep_after_training_state (bool): Whether to keep after-training state of bfes cards, default is False
        multi_unit_bonus_evaluation (str): Area item multi_unit evaluation: "by_deck" (default), "force_on", or "force_off".
        multi_live_teammate_score_up (int): Score up of single multi-live teammate, default is None (None means copying self score up)
        multi_live_teammate_power (int): Power of each of four teammates; used for praise, encore ownership and teammate PT contribution under the same-chart/AP assumption. None copies self power.
        best_skill_as_leader (bool): Whether to use the best skill card as leader, default is True
        multi_live_score_up_lower_bound (float): Lower bound of multi live score up, only available when live_type is "multi", default is 0
        skill_order_choose_strategy (str): Strategy for skill order choose in ["average", "max", "min", "specific"], default is "average"
        specific_skill_order (List[int]): Zero-based activation order with member entries, required for "specific". Encore remains last; multiplayer uses the higher-power player's skill (self on ties).
        ga_options (DeckRecommendGaOptions): Genetic algorithm options
        area_item_config (dict): Area item simulation. Supports mode current/empty/max/uniform/minimum and per-item levels in items.
        character_rank_config (dict): Character rank simulation with mode current/max/fixed and per-character overrides.
        honor_config (dict): Honor simulation with mode current/none and per-honor enabled/level overrides.
        mysekai_config (dict): MySekai fixture, gate, and canvas simulation settings.
    """
    target: Optional[str]
    algorithm: Optional[str]
    algorithms: Optional[list[str]]
    parallel_algorithms: Optional[bool]
    region: str
    user_data: Optional[DeckRecommendUserData]
    user_data_file_path: Optional[str]
    user_data_str: Optional[Union[str, bytes]]
    live_type: str
    music_id: int
    music_diff: str
    event_id: Optional[int]
    event_me_unit: Optional[str]
    event_attr: Optional[str]
    event_unit: Optional[str]
    event_type: Optional[str]
    world_bloom_event_turn: Optional[int]
    world_bloom_event_group: Optional[int]
    world_bloom_character_id: Optional[int]
    challenge_live_character_id: Optional[int]
    limit: Optional[int]
    member: Optional[int]
    timeout_ms: Optional[int]
    rarity_1_config: Optional[DeckRecommendCardConfig]
    rarity_2_config: Optional[DeckRecommendCardConfig]
    rarity_3_config: Optional[DeckRecommendCardConfig]
    rarity_birthday_config: Optional[DeckRecommendCardConfig]
    rarity_4_config: Optional[DeckRecommendCardConfig]
    single_card_configs: Optional[List[DeckRecommendSingleCardConfig]]
    filter_other_unit: Optional[bool]
    fixed_cards: Optional[List[int]]
    fixed_characters: Optional[List[int]]
    own_all_bonus_cards: Optional[bool]
    bonus_card_attr: Optional[str]
    bonus_card_unit: Optional[str]
    bonus_card_config: Optional[DeckRecommendCardConfig]
    target_bonus_list: Optional[List[int]]
    skill_reference_choose_strategy: Optional[str]
    keep_after_training_state: Optional[bool]
    multi_unit_bonus_evaluation: Optional[str]
    multi_live_teammate_score_up: Optional[int]
    multi_live_teammate_power: Optional[int]
    best_skill_as_leader: Optional[bool]
    multi_live_score_up_lower_bound: Optional[float]
    skill_order_choose_strategy: Optional[str]
    specific_skill_order: Optional[List[int]]
    ga_options: Optional[DeckRecommendGaOptions]
    area_item_config: Optional[Dict[str, Any]]
    character_rank_config: Optional[Dict[str, Any]]
    honor_config: Optional[Dict[str, Any]]
    mysekai_config: Optional[Dict[str, Any]]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'DeckRecommendOptions':
        ...


class RecommendCard:
    """
    Card recommendation result
    Attributes:
        card_id (int): Card ID
        character_id (int): Character ID
        card_rarity_type (int): Card rarity type enum ID
        attr (int): Attribute enum ID
        total_power (int): Total power of the card
        base_power (int): Base power of the card
        area_item_bonus_power (int): Area item contribution to the card power
        character_bonus_power (int): Character rank contribution to the card power
        fixture_bonus_power (int): MySekai fixture contribution to the card power
        gate_bonus_power (int): MySekai gate contribution to the card power
        event_bonus_rate (float): Event bonus rate of the card
        support_deck_bonus_rate (float): WorldLink support deck bonus rate of the card
        master_rank (int): Master rank of the card
        level (int): Level of the card
        skill_level (int): Skill level of the card
        skill_score_up (float): Skill score up of the card
        skill_life_recovery (int): Skill life recovery of the card
        episode1_read (bool): Whether episode 1 is read
        episode2_read (bool): Whether episode 2 is read
        after_training (bool): Whether the card is after special training
        default_image (str): Default image of the card in ["original", "special_training"]
        has_canvas_bonus (bool): Whether the card has canvas bonus
    """
    card_id: int
    character_id: int
    card_rarity_type: int
    attr: int
    total_power: int
    base_power: int
    area_item_bonus_power: int
    character_bonus_power: int
    fixture_bonus_power: int
    gate_bonus_power: int
    event_bonus_rate: float
    support_deck_bonus_rate: float
    master_rank: int
    level: int
    skill_level: int
    skill_score_up: float
    skill_life_recovery: int
    episode1_read: bool
    episode2_read: bool
    after_training: bool
    default_image: str
    has_canvas_bonus: bool

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'RecommendCard':
        ...


class RecommendSupportDeck:
    """WorldLink support deck selected for one recommended main deck."""
    character_id: int
    capacity: int
    bonus_rate: float
    cards: List[RecommendCard]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'RecommendSupportDeck':
        ...


class RecommendDeck:
    """
    Deck recommendation result
    Attributes:
        score (int): Event PT, or live score for challenge and no-event score targets
        live_score (int): Live score of the deck, independent of recommendation target
        mysekai_event_point (int): event point of the deck obtained in mysekai
        total_power (int): Total power of the deck
        base_power (int): Base power of the deck
        area_item_bonus_power (int): Area item bonus power of the deck
        character_bonus_power (int): Character bonus power of the deck
        honor_bonus_power (int): Honor bonus power of the deck
        fixture_bonus_power (int): Fixture bonus power of the deck
        gate_bonus_power (int): Gate bonus power of the deck
        event_bonus_rate (float): Event bonus rate of the deck
        support_deck_bonus_rate (float): Support deck bonus rate of the deck
        multi_live_score_up (float): final score up of the deck in multi live
        event_diff_attr_bonus_rate (float): WorldLink different-attribute bonus rate
        event_shuffle_unit_bonus_rate (float): WorldLink finale shuffle-unit bonus rate
        wl_sub_deck (RecommendSupportDeck): Best WorldLink support deck for this main deck, when applicable
        algorithms (List[str]): algorithms that found this deck, ordered as requested
        score_min (Optional[int]): All-PERFECT lower bound of score, using the least favourable skill order
            (the given order for "specific"); None for mysekai
        score_max (Optional[int]): All-PERFECT upper bound of score
        score_max_source (Optional[str]): Where score_max comes from: "skill_order" (most favourable skill order),
            "micro" (frame-level timing with chart data), or None when it equals score_min
        live_score_min (Optional[int]): Same as score_min for live score
        live_score_max (Optional[int]): Same as score_max for live score
        live_score_max_source (Optional[str]): Same as score_max_source for live score
        cards (List[RecommendCard]): List of recommended cards in the deck
    """
    score: int
    live_score: int
    mysekai_event_point: int
    total_power: int
    base_power: int
    area_item_bonus_power: int
    character_bonus_power: int
    honor_bonus_power: int
    fixture_bonus_power: int
    gate_bonus_power: int
    event_bonus_rate: float
    support_deck_bonus_rate: float
    multi_live_score_up: float
    event_diff_attr_bonus_rate: float
    event_shuffle_unit_bonus_rate: float
    wl_sub_deck: Optional[RecommendSupportDeck]
    algorithms: List[str]
    score_min: Optional[int]
    score_max: Optional[int]
    score_max_source: Optional[str]
    live_score_min: Optional[int]
    live_score_max: Optional[int]
    live_score_max_source: Optional[str]
    cards: List[RecommendCard]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'RecommendDeck':
        ...


class DeckRecommendResult:
    """
    Deck recommendation result
    Attributes:
        decks (List[RecommendDeck]): List of recommended decks
        total_ms (float): engine-side wall time of the whole recommend call, in milliseconds
        algorithm_ms (Dict[str, float]): search time of each requested algorithm, in
            milliseconds; with parallel_algorithms the values overlap and sum above total_ms
    """
    decks: List[RecommendDeck]
    total_ms: float
    algorithm_ms: Dict[str, float]

    def to_dict(self) -> Dict[str, Any]:
        ...
    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> 'DeckRecommendResult':
        ...


class SekaiDeckRecommend:
    """
    Class for event or challenge live deck recommendation  

    Example usage:
    ```
    from sekai_deck_recommend import SekaiDeckRecommend, DeckRecommendOptions
   
    sekai_deck_recommend = SekaiDeckRecommend()

    sekai_deck_recommend.update_masterdata("base/dir/of/masterdata", "jp")
    sekai_deck_recommend.update_musicmetas("file/path/of/musicmetas", "jp")

    options = DeckRecommendOptions()
    options.algorithm = "ga"
    options.region = "jp"
    options.user_data_file_path = "user/data/file/path"
    options.live_type = "multi"
    options.music_id = 74
    options.music_diff = "expert"
    options.event_id = 160
    
    result = sekai_deck_recommend.recommend(options)
    ```

    For more details about the options, please refer docstring of `DeckRecommendOptions` class.
    """

    def __init__(self) -> None:
        ...

    def update_masterdata(self, base_dir: str, region: str) -> None:
        """
        Update master data of the specific region from a local directory
        Args:
            base_dir (str): Base directory of master data
            region (str): Region in ["jp", "en", "tw", "kr", "cn"]
        """
        ...

    def update_masterdata_from_strings(
        self,
        data: Dict[str, Union[str, bytes]],
        region: str,
        shared_region: Optional[str] = None,
    ) -> None:
        """
        Update master data of the specific region from dictionary of string or bytes
        Args:
            data (Dict[str, bytes]): Dictionary of master data jsons in string or bytes
                example: data = {
                    "cards": "...",
                    "events": "...",
                }
            region (str): Region in ["jp", "en", "tw", "kr", "cn"]
            shared_region (Optional[str]): Loaded region whose common master data can be reused.
                Supply honors for the requested region.
        """
        ...

    def update_musicmetas(self, file_path: str, region: str) -> None:
        """
        Update music metas of the specific region from a local file
        Args:
            file_path (str): File path of music metas
            region (str): Region in ["jp", "en", "tw", "kr", "cn"]
        """
        ...

    def update_musicmetas_from_string(
        self,
        data: Union[str, bytes],
        region: str,
        shared_region: Optional[str] = None,
    ) -> None:
        """
        Update music metas of the specific region from string or bytes
        Args:
            data (bytes): String or bytes of music metas json
            region (str): Region in ["jp", "en", "tw", "kr", "cn"]
            shared_region (Optional[str]): Loaded region whose parsed music metas can be reused
        """
        ...

    def update_music_rules(
        self,
        data: bytes,
        region: str,
        shared_region: Optional[str] = None,
    ) -> None:
        """
        Update chart scoring rules (rules.pb) of the specific region; empty bytes remove them
        Args:
            data (bytes): rules.pb produced by Resona-Asset-Updater
            region (str): Region in ["jp", "en", "tw", "kr", "cn"]
            shared_region (Optional[str]): Loaded region whose rules can be reused
        """
        ...

    def recommend(self, options: DeckRecommendOptions, chart: Optional[bytes] = None) -> DeckRecommendResult:
        """
        Recommend event or challenge live decks
        Args:
            options (DeckRecommendOptions): Options for deck recommendation
            chart (Optional[bytes]): Chart data (charts/{music_id}_{music_diff}.pb) of the requested music.
                With it and music rules loaded, score_max includes frame-level timing.
        Returns:
            DeckRecommendResult: Recommended decks sorted by score descending
        """
        ...
