from craftbot import CraftBot, run_cli


class HumanoidBot(CraftBot):
    """Pursue nearby zombies at night and return to the spawn post."""
    guard = True


if __name__ == '__main__':
    run_cli(HumanoidBot)
