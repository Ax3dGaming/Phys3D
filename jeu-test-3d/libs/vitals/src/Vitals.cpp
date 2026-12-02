#include "vitals/Vitals.hpp"

#include <algorithm>

namespace game {

Vitals::Vitals(VitalsConfig config)
    : m_config(config),
      m_health(config.maxHealth),
      m_stamina(config.maxStamina) {}

void Vitals::reset() {
    m_health = m_config.maxHealth;
    m_stamina = m_config.maxStamina;
    m_timeSinceDamage = 999.0f;
    m_timeSinceStaminaUse = 999.0f;
    m_invulnTimer = 0.0f;
    m_respawnTimer = 0.0f;
    m_damageFlash = 0.0f;
    m_healFlash = 0.0f;
    m_exhausted = false;
}

void Vitals::update(float dt) {
    if (dt <= 0.0f) return;

    m_damageFlash = std::max(0.0f, m_damageFlash - dt * 2.4f);
    m_healFlash = std::max(0.0f, m_healFlash - dt * 2.4f);

    if (!isAlive()) {
        m_respawnTimer = std::max(0.0f, m_respawnTimer - dt);
        return;
    }

    m_invulnTimer = std::max(0.0f, m_invulnTimer - dt);
    m_timeSinceDamage += dt;
    m_timeSinceStaminaUse += dt;

    // Passive health regeneration after delay without taking damage
    if (m_health < m_config.maxHealth && m_timeSinceDamage >= m_config.healthRegenDelay) {
        m_health = std::min(m_config.maxHealth, m_health + m_config.healthRegenRate * dt);
    }

    // Stamina regeneration after brief rest
    if (m_stamina < m_config.maxStamina && m_timeSinceStaminaUse >= m_config.staminaRegenDelay) {
        m_stamina = std::min(m_config.maxStamina, m_stamina + m_config.staminaRegenRate * dt);
        if (m_exhausted && m_stamina >= m_config.exhaustedRecoveryThreshold) {
            m_exhausted = false;
        }
    }
}

bool Vitals::takeDamage(float amount, bool bypassCooldown) {
    if (!isAlive() || amount <= 0.0f) return false;
    if (!bypassCooldown && m_invulnTimer > 0.0f) return false;

    m_health = std::max(0.0f, m_health - amount);
    m_timeSinceDamage = 0.0f;
    m_damageFlash = std::min(1.0f, m_damageFlash + std::clamp(amount / 35.0f, 0.25f, 1.0f));

    if (!bypassCooldown) {
        m_invulnTimer = m_config.damageInvulnDuration;
    }

    if (m_health <= 0.0f) {
        m_respawnTimer = m_config.respawnDelay;
    }
    return true;
}

void Vitals::heal(float amount) {
    if (!isAlive() || amount <= 0.0f) return;
    if (m_health < m_config.maxHealth) {
        m_health = std::min(m_config.maxHealth, m_health + amount);
        m_healFlash = std::min(1.0f, m_healFlash + 0.35f);
    }
}

void Vitals::restoreStamina(float amount) {
    if (!isAlive() || amount <= 0.0f) return;
    m_stamina = std::min(m_config.maxStamina, m_stamina + amount);
    if (m_exhausted && m_stamina >= m_config.exhaustedRecoveryThreshold) {
        m_exhausted = false;
    }
}

bool Vitals::canSprint() const noexcept {
    return isAlive() && !m_exhausted && m_stamina > 0.5f;
}

bool Vitals::canJump() const noexcept {
    return isAlive() && m_stamina >= m_config.jumpCost;
}

bool Vitals::consumeSprint(float dt) {
    if (!canSprint()) return false;

    m_stamina = std::max(0.0f, m_stamina - m_config.sprintDrainRate * dt);
    m_timeSinceStaminaUse = 0.0f;
    if (m_stamina <= 0.0f) {
        m_exhausted = true;
    }
    return true;
}

bool Vitals::consumeJump() {
    return consumeStamina(m_config.jumpCost);
}

bool Vitals::consumeStamina(float cost) {
    if (!isAlive() || cost <= 0.0f || m_stamina < cost) return false;

    m_stamina = std::max(0.0f, m_stamina - cost);
    m_timeSinceStaminaUse = 0.0f;
    if (m_stamina <= 0.0f) {
        m_exhausted = true;
    }
    return true;
}

float Vitals::healthRatio() const noexcept {
    return (m_config.maxHealth > 0.0f) ? (m_health / m_config.maxHealth) : 0.0f;
}

float Vitals::staminaRatio() const noexcept {
    return (m_config.maxStamina > 0.0f) ? (m_stamina / m_config.maxStamina) : 0.0f;
}

} // namespace game

