"""Independent reconstruction of the E03 reset panels and observable detector."""

from e03_statistics import STRIDE, mix, require


ORIGINS = ("reward_modulated", "sham")
PANELS = {"changing": 20480, "stable": 20481}
RECURRENCE_PANELS = {"changing": 21504, "stable": 21505}
ATTENUATION_PANELS = {"changing": 22528, "stable": 22529}
GATE_TRANSFER_PANELS = {"changing": 23552, "stable": 23553}
GATE_ROUTING_PANELS = {"changing": 24576, "stable": 24577}
LIFETIMES, BLOCKS, CHOICES = 64, 8, 24
STEPS = BLOCKS * CHOICES


def assessment_seeds(manifest):
    seeds = tuple(manifest["seeds"])
    require(seeds and len(set(seeds)) == len(seeds), "invalid seed panel")
    require((manifest["blocks"], manifest["choices"], manifest["assessment_lifetimes"],
             manifest["stable_assessment_lifetimes"]) == (BLOCKS, CHOICES, LIFETIMES, LIFETIMES),
            "archive geometry differs from the assessment protocol")
    return seeds


def fold(word, *coordinates):
    for coord in coordinates:
        word = mix(word + STRIDE + coord)
    return word


def sign_bits(seed, panel, lifetime, panel_key=None):
    key = PANELS[panel] if panel_key is None else panel_key
    state = fold(mix(seed ^ 0xF6A7692EB81E4A13), key, lifetime)
    for _ in range(STEPS):
        state += STRIDE
        yield mix(state) & 1


def sign_fingerprint(bits):
    word = 0
    for bit in bits:
        word = fold(word, bit)
    return word


def rotation_offset(seed, panel_key, lifetime):
    state = fold(mix(seed ^ 0x8F37A420D1CB695E), panel_key, lifetime)
    bound = STEPS - 2
    threshold = (1 << 64) % bound
    while True:
        state += STRIDE
        word = mix(state)
        if word >= threshold:
            return 1 + word % bound


def bandit_draws(seed, panel, lifetime, panel_key=None, fixed_arm=None):
    key = PANELS[panel] if panel_key is None else panel_key
    mapping_key = fold(mix(seed ^ 1), key, lifetime)
    reward_key = fold(mix(seed ^ 2), key, lifetime)
    stable_arm = seed & 1 if fixed_arm is None else fixed_arm
    mappings = [fold(mapping_key, block, 0, 0, 0) & 1 if panel == "changing" else stable_arm
                for block in range(BLOCKS)]
    switches = [block * CHOICES for block in range(1, BLOCKS) if mappings[block] != mappings[block - 1]]
    potentials = []
    for step in range(STEPS):
        block, choice = divmod(step, CHOICES)
        reward_words = []
        for arm in range(2):
            attempt = 0
            word = fold(reward_key, block, choice, attempt, arm)
            while word == 0:
                attempt += 1
                word = fold(reward_key, block, choice, attempt, arm)
            reward_words.append(word % 5 < (4 if arm == mappings[block] else 1))
        potentials.append(reward_words)
    return mappings, switches, potentials


def panel_tape(seed, panel, lifetime, panel_key=None):
    return (*bandit_draws(seed, panel, lifetime, panel_key),
            sign_fingerprint(sign_bits(seed, panel, lifetime, panel_key)))


def read_bandit_tape(row, seed, mappings, potentials, key):
    tape = row["feedback_tape"]
    require(row["seed"] == str(seed), f"wrong seed at {key}")
    require(len(tape) == STEPS and all(symbol in "0123" for symbol in tape), f"invalid feedback tape at {key}")
    outcomes = tuple(map(int, tape))
    correct, rewards = 0, 0
    for step, symbol in enumerate(outcomes):
        arm, reward = divmod(symbol, 2)
        require(potentials[step][arm] == reward, f"reward differs from its paired draw at {key}, choice {step}")
        correct += arm == mappings[step // CHOICES]
        rewards += reward
    require((int(row["choices"]), int(row["suboptimal"]), int(row["rewards"])) == (STEPS, STEPS - correct, rewards),
            f"choice tally mismatch at {key}")
    return outcomes



def detector_state(state, symbol):
    evidence, accepted = state
    arm, reward = divmod(symbol, 2)
    evidence = max(-3, min(3, evidence + (1 if arm != reward else -1)))
    return evidence, evidence if abs(evidence) == 3 else accepted


def observable_steps(tape, state=(0, 0)):
    schedule = []
    for step, symbol in enumerate(tape, 1):
        accepted = state[1]
        state = detector_state(state, symbol)
        if accepted and state[1] != accepted and step < len(tape):
            schedule.append(step)
    return schedule


def uncertainty_steps(tape):
    schedule = []
    state = (0, 0)
    ready = False
    for step, symbol in enumerate(tape, 1):
        state = detector_state(state, symbol)
        evidence = state[0]
        if abs(evidence) == 3:
            ready = True
        elif evidence == 0 and ready:
            ready = False
            if step < len(tape):
                schedule.append(step)
    return schedule


def attenuation_tape(outcomes, reset_steps):
    gains = []
    resets = set(reset_steps)
    state = (0, 0)
    for step, symbol in enumerate(outcomes):
        evidence, accepted = state
        gains.append(str(abs(evidence) if accepted and step not in resets else 3))
        state = detector_state(state, symbol)
    return "".join(gains)
