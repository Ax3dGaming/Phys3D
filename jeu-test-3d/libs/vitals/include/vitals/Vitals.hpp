#pragma once

namespace game {

struct VitalsConfig {
    float maxHealth{100.0f};
    float healthRegenDelay{5.0f};
    float healthRegenRate{6.0f};

    float maxStamina{100.0f};
    float sprintDrainRate{28.0f};
    float jumpCost{18.0f};
    float staminaRegenDelay{1.1f};
    float staminaRegenRate{26.0f};
    float exhaustedRecoveryThreshold{20.0f};

    float damageInvulnDuration{0.25f};
    float respawnDelay{2.0f};
};

class Vitals {
public:
    explicit Vitals(VitalsConfig config = {});

    void reset();
    void update(float dt);

    /// Applies damage (respecting short invulnerability cooldown unless bypassCooldown is true).
    /// Returns true if damage was applied.
    bool takeDamage(float amount, bool bypassCooldown = false);

    void heal(float amount);
    void restoreStamina(float amount);

    [[nodiscard]] bool canSprint() const noexcept;
    [[nodiscard]] bool canJump() const noexcept;

    /// Drains stamina for sprinting over dt seconds. Returns true if sprint succeeded.
    bool consumeSprint(float dt);

    /// Deducts jump stamina cost. Returns true if jump succeeded.
    bool consumeJump();

    /// Deducts an arbitrary stamina cost (e.g. gravity shift ability).
    bool consumeStamina(float cost);

    [[nodiscard]] float health() const noexcept { return m_health; }
    [[nodiscard]] float maxHealth() const noexcept { return m_config.maxHealth; }
    [[nodiscard]] float healthRatio() const noexcept;

    [[nodiscard]] float stamina() const noexcept { return m_stamina; }
    [[nodiscard]] float maxStamina() const noexcept { return m_config.maxStamina; }
    [[nodiscard]] float staminaRatio() const noexcept;

    [[nodiscard]] bool isAlive() const noexcept { return m_health > 0.0f; }
    [[nodiscard]] bool isExhausted() const noexcept { return m_exhausted; }
    [[nodiscard]] bool readyToRespawn() const noexcept { return !isAlive() && m_respawnTimer <= 0.0f; }

    [[nodiscard]] float damageFlash() const noexcept { return m_damageFlash; }
    [[nodiscard]] float healFlash() const noexcept { return m_healFlash; }

private:
    VitalsConfig m_config{};
    float m_health{100.0f};
    float m_stamina{100.0f};

    float m_timeSinceDamage{999.0f};
    float m_timeSinceStaminaUse{999.0f};
    float m_invulnTimer{0.0f};
    float m_respawnTimer{0.0f};

    float m_damageFlash{0.0f};
    float m_healFlash{0.0f};
    bool m_exhausted{false};
};

} // namespace game

