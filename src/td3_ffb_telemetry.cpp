#include "td3_ffb_telemetry.h"

#include <algorithm>
#include <cmath>

namespace td3
{
    namespace
    {
        constexpr float kPi = 3.14159265f;
        constexpr float kSettle = 3.0f; // Sekunden nach dem Finden des Autos, bis Stöße zählen und die Kraft ganz da ist
        constexpr float kGone = 1.0f;   // fehlt das Auto kürzer (ein Bild lang, mitten im Unfall), gilt es nicht als neu gefunden
        constexpr float kSwing = 0.4f;  // so lange drückt das Lenkrad nach einem Unfall in eine Richtung, bevor es umschlägt: ein Schlag, kein Rütteln
        constexpr float kSwingPause = 0.5f; // danach zählt so lange kein neuer Stoß
        // Die Lenkkräfte des Modells reichten bis 1, die des Spiels selbst bis 0,38: bei gleicher Gesamtstärke war das
        // Lenkrad gut doppelt so schwer. So viel bleibt von Rückstellung, Kurvenkraft, Halten und leichten Berührungen.
        constexpr float kLevel = 0.5f;
        constexpr float kFrozen = 0.15f; // steht das fahrende Auto so lange auf der Stelle, zeigt das Spiel einen Unfall
        // Die Welt des Spiels misst etwa in Dezimetern: 1 km/h sind 2.8 Einheiten je Sekunde (Position gegen Tacho)
        constexpr float kUnitsPerMs = 10.0f;
        constexpr float kG = 9.81f;

        float clamp1(float v) { return std::clamp(v, -1.0f, 1.0f); }
        float follow(float now, float target, float dt, float seconds) { return now + (target - now) * std::min(1.0f, dt / seconds); }
    }

    void FfbTelemetry::jolt(float amp, float hz, float decay)
    {
        Jolt &j = m_jolts[m_nextJolt];
        m_nextJolt = (m_nextJolt + 1) % 6;
        j = {amp, hz, 0, decay};
    }

    float FfbTelemetry::noise()
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>(m_seed >> 8) / 8388608.0f - 1.0f;
    }

    void FfbTelemetry::frame(const Telemetry &t, double now, float steer)
    {
        m_steer = steer;
        m_valid = t.valid;
        if (!t.valid)
        {
            m_havePrev = false;
            if (m_lostAt < 0)
                m_lostAt = now;
            return;
        }
        if (m_lostAt >= 0)
        {
            if (now - m_lostAt > kGone)
                m_since = 0;
            m_lostAt = -1;
        }
        // Das Auto steht schon im Speicher, während das Rennen noch lädt, und wird dann auf die Strecke gesetzt: bis es
        // dort ruhig steht, gibt es weder Stöße noch Unfälle (und step() blendet die Kraft erst ein).
        const bool settled = m_since > kSettle;
        m_speedN = std::clamp(t.speed / 200.0f, 0.0f, 1.3f);
        const float slow = 1.0f - std::min(1.0f, t.speed / 30.0f);

        // Motor: das Brummen folgt der Drehzahl (tief genug, dass ein Lenkrad es zeigt); im Stand mit Gas (Start) schüttelt
        // es, das Drehmoment des Motors kippt das Lenkrad etwas zur Seite, jeder Gasstoß ruckt, am Begrenzer brummt es. Alles rund
        // und weich einsetzend: ein Rechteck am Begrenzer und schnelleres Zittern fühlten sich spitz an
        m_engineHz = std::clamp(static_cast<float>(t.rpm) / 160.0f, 8.0f, 34.0f);
        m_engineAmp = m_c.engine * 0.06f * (0.3f + 0.7f * t.revs) + m_c.rev * 0.11f * slow * t.revs * (0.4f + 0.6f * t.throttle);
        m_revPushTarget = m_c.rev * 0.16f * slow * std::max(0.0f, t.revs - 0.1f);
        if (t.revs - m_revs > 0.06f && slow > 0.5f)
            jolt(std::min(1.0f, (t.revs - m_revs) * 3.0f) * 0.2f * m_c.rev, 6, 7);
        m_revs = t.revs;
        m_limiter = t.revs > 0.97f && t.throttle > 0.5f ? m_c.rev * 0.06f : 0.0f;
        m_brakeAmp = t.brake > 0.3f && t.speed > 25 ? m_c.brake * 0.08f * t.brake * std::min(1.0f, t.speed / 100.0f) : 0.0f;
        // Dämpfung: im Stand schwer, in Fahrt mit der Geschwindigkeit wachsend
        m_damper = std::clamp(m_c.standstill * 0.4f * slow + m_c.damping * (0.15f + 0.2f * std::min(1.0f, m_speedN)), 0.0f, 1.0f);

        // (die Höhe allein zählt nicht: sie liest sich in einzelnen Bildern als 0, während das Spiel sie schreibt)
        const bool moved = !m_havePrev || t.position[0] != m_pos[0] || t.position[2] != m_pos[2];
        if (!moved)
        {
            // Ein schwerer Unfall: das Spiel hält das Auto mitten in der Fahrt an (Tempo und Ort bleiben stehen), zeigt
            // den Unfall einige Sekunden und setzt es dann zurück auf die Strecke. Berührung oder Tempoverlust meldet es
            // dabei nicht. Das Lenkrad schlägt hin, zurück und noch einmal hin.
            if (settled && !m_frozen && t.speed > 25.0f && ++m_still >= 6 && now - m_stepTime > kFrozen && now >= m_quietUntil) // (sechs Bilder: ein Hänger des Rechners ist keiner)
            {
                m_frozen = true;
                m_kick = (m_latTarget > 0.1f ? 1.0f : m_latTarget < -0.1f ? -1.0f : noise() > 0 ? 1.0f : -1.0f) * m_c.collision;
                m_kickTime = 0;
                m_kickLength = 3.0f * kSwing;
                m_latTarget = m_slipTarget = 0;
            }
            return;
        }
        m_frozen = false;
        m_still = 0;
        // Steht das Auto lange (eine Unfallszene) oder wird es versetzt (zurück auf die Strecke), ist der Unterschied zum
        // letzten Schritt kein Stoß: von vorn anfangen und kurz nichts zählen.
        if (m_havePrev)
        {
            const float gap = static_cast<float>(now - m_stepTime);
            const float way = std::hypot(t.position[0] - m_pos[0], t.position[2] - m_pos[2]);
            const float most = std::max(t.speed, m_prevSpeed) * 2.8f * std::min(gap, 0.1f) * 2.5f + 30.0f;
            if ((gap > 0.25f && std::fabs(m_prevSpeed - t.speed) > 3.0f) || way > most)
            {
                m_havePrev = false;
                m_quietUntil = now + 1.0;
                m_latTarget = m_slipTarget = 0;
            }
        }
        const float dt = m_havePrev ? std::clamp(static_cast<float>(now - m_stepTime), 1.0f / 60, 0.1f) : 0.0f;
        // vorne ist gegen die gespeicherte Richtung; rechts so, dass eine Rechtskurve nach rechts beschleunigt
        const float fx = -t.direction[0], fz = -t.direction[1], rx = t.direction[1], rz = -t.direction[0];
        const float heading = std::atan2(t.direction[1], t.direction[0]);
        if (m_havePrev && dt > 0)
        {
            const float vx = (t.position[0] - m_pos[0]) / dt, vz = (t.position[2] - m_pos[2]) / dt, vy = (t.position[1] - m_pos[1]) / dt;
            const float vf = vx * fx + vz * fz, vr = vx * rx + vz * rz;
            // Schlupfwinkel: positiv fährt das Auto rechts an seiner Nase vorbei
            if (t.speed > 15)
                m_slipTarget = std::atan2(vr, std::max(1.0f, std::fabs(vf)));
            else
                m_slipTarget = 0;
            const float ar = ((vx - m_vel[0]) * rx + (vz - m_vel[1]) * rz) / dt / kUnitsPerMs / kG; // Querbeschleunigung in g
            m_latTarget = std::clamp(ar, -3.0f, 3.0f);
            float yaw = heading - m_heading;
            yaw = std::remainder(yaw, 2 * kPi);
            m_vel[0] = vx;
            m_vel[1] = vz;

            // Berührung (das Spiel meldet sie: 1 und 2 Wand, 4 Fahrzeug, 8 harter Stoß) oder ein plötzlicher Verlust an
            // Geschwindigkeit (Bremsen nimmt je Schritt höchstens etwa 2 km/h): das Lenkrad schlägt zur Seite, in die das
            // Auto geworfen wird, schlägt zurück und nach einem harten Stoß noch einmal hin, ohne Rütteln. Die Seite aus
            // der Querbeschleunigung, sonst aus der Drehung des Autos.
            const float loss = std::max(0.0f, m_prevSpeed - t.speed);
            const int fresh = t.contact & ~m_contact;
            const bool sudden = loss > (t.brake > 0.5f ? 4.5f : 3.0f);
            if (settled && now >= m_quietUntil && ((t.contact && (fresh || loss > 2.5f)) || sudden))
            {
                // (die Wand meldet das Spiel mit ihrer Seite: 1 links, 2 rechts, gemessen am 24. Dezember 2026)
                const int wall = t.contact & 3;
                const float side = wall == 1 ? 1.0f : wall == 2 ? -1.0f : ar > 0.15f ? 1.0f : ar < -0.15f ? -1.0f : yaw > 0.004f ? 1.0f : yaw < -0.004f ? -1.0f : (noise() > 0 ? 1.0f : -1.0f);
                // ein harter Schlag schüttelt immer kräftig, ein anderes Auto deutlich, eine Wand nach dem Tempoverlust
                const float least = ((t.contact & 8) || sudden) ? 0.85f : (t.contact & 4) ? 0.65f : 0.45f;
                const float hit = std::clamp(0.45f + loss / 12.0f + std::fabs(m_latTarget) * 0.08f, least, 1.0f); // (begrenzt: an der Wand springt die Position)
                float strength = m_c.collision;
                if (t.contact & 4)
                    strength = m_c.contact; // ein anderes Fahrzeug
                else if ((t.contact & 3) && !(t.contact & 8) && !sudden)
                    strength = m_c.wall;
                float kick = side * hit * strength * (((t.contact & 8) || sudden) ? 1.0f : kLevel); // ein Streifen schlägt leichter
                bool heavy = hit >= 0.7f;
                // An der Wand kostet fast jede Berührung 3 bis 8 km/h, und das Spiel meldet dabei auch ohne Tempoverlust
                // harte Stöße: dort zählt allein, wie viel Tempo wirklich verloren geht, bei 20 km/h die ganze Kraft.
                if (wall || (m_wallHit && m_wallTime > 0 && !(t.contact & 4)))
                {
                    const float impact = std::clamp((loss - 4.0f) / 16.0f, 0.0f, 1.0f);
                    kick = side * m_c.wall * (0.2f + 0.65f * impact);
                    heavy = impact > 0.5f;
                }
                // Das Lenkrad schlägt einmal zur Seite des Aufpralls, einmal zurück und nach einem harten Stoß noch einmal
                // schwächer hin; dann ist Ruhe. Ein Unfall bremst über viele Schritte, und jeder meldet sich: der laufende
                // Schlag wird davon höchstens stärker, nicht länger, und beginnt nicht von vorn.
                if (m_kickTime >= m_kickLength + kSwingPause)
                {
                    m_kick = kick;
                    m_kickTime = 0;
                    m_kickLength = (heavy ? 3.0f : 2.0f) * kSwing;
                }
                else if (kickLeft() > 0)
                {
                    m_kick = (m_kick < 0 ? -1.0f : 1.0f) * std::max(std::fabs(m_kick), std::fabs(kick));
                    if (heavy)
                        m_kickLength = 3.0f * kSwing; // aus dem Streifen wurde ein harter Stoß
                }
            }
            // an der Wand oder einem Auto entlang: hält das Lenkrad weg davon und schabt
            if (t.contact & 7)
                m_wallHit = !(t.contact & 4);
            m_wallTime = (t.contact & 7) ? 0.3f : std::max(0.0f, m_wallTime - dt);
            m_holdTarget = m_wallTime > 0 ? clamp1(ar * 0.4f) * 0.6f * ((t.contact & 4) ? m_c.contact : m_c.wall) : 0.0f;
            m_contact = t.contact;

            // Federung: Bodenwellen und Untergrund
            float susp = 0;
            for (float s : t.suspension)
                susp += s;
            susp /= 5;
            const float dsusp = susp - m_susp;
            m_susp = susp;
            // Der Aufbau taucht auch beim Bremsen, Anfahren und in Kurven ein, auf glatter Straße: das ist eine Bewegung in
            // eine Richtung über mehrere Schritte. Ein Stoß vom Boden kehrt sofort um. Deshalb zählt, wie sehr sich die
            // Änderung selbst ändert, und erst ab einer Schwelle.
            const float shake = std::max(0.0f, std::fabs(dsusp - m_dsusp) * 0.5f - 0.015f);
            m_dsusp = dsusp;
            if (settled && shake > 0.05f)
                jolt(std::clamp(shake * 2.0f, 0.0f, 0.7f) * m_c.bump * (dsusp > 0 ? 1.0f : -1.0f), 7 + 3 * noise(), 6);
            // die Unruhe der Federung (gleitend) gibt das Rumpeln des Untergrunds
            m_roughTarget = std::min(0.18f, m_roughTarget * 0.85f + shake * 0.9f) * std::min(1.0f, t.speed / 40.0f);
            (void)vy;

            // Gangwechsel: ein Schlag (abwechselnd zur Seite, wie ein Ruck durch den Antrieb) und ein kurzes Rattern
            if (t.gear != m_gear && m_gear)
            {
                m_shiftSign = -m_shiftSign;
                m_shift = m_shiftSign * (t.gear > m_gear ? 0.5f : 0.6f) * m_c.shift;
                jolt((t.gear > m_gear ? 0.3f : 0.4f) * m_c.shift, 30, 14);
            }
            // Traktion: das Spiel lässt rutschen, oder die Räder drehen beim Anfahren durch
            const bool spinning = t.speed < 45 && t.throttle > 0.8f && t.revs > 0.8f;
            m_lightTarget = (t.skid ? 0.55f : 0.0f) + (spinning ? 0.3f : 0.0f);
            m_spin = spinning || t.skid ? m_c.traction * (t.skid ? 0.06f : 0.08f) : 0.0f;
        }
        else
            m_susp = (t.suspension[0] + t.suspension[1] + t.suspension[2] + t.suspension[3] + t.suspension[4]) / 5;
        m_gear = t.gear;
        m_prevSpeed = t.speed;
        m_heading = heading;
        for (int i = 0; i < 3; ++i)
            m_pos[i] = t.position[i];
        m_stepTime = now;
        m_havePrev = true;
    }

    float FfbTelemetry::step(float dt)
    {
        // hin, zurück, schwächer hin: jeder Schlag steigt weich an und fällt weich ab
        const int swing = static_cast<int>(m_kickTime / kSwing);
        const float push = kickLeft() > 0 ? std::sqrt(std::sin((m_kickTime / kSwing - static_cast<float>(swing)) * kPi)) : 0.0f;
        m_crash = clamp1(m_kick * push * (swing % 2 ? -1.0f : 1.0f) * (swing == 2 ? 0.6f : 1.0f) * m_c.master);
        m_kickTime += dt;
        if (!m_valid)
        {
            m_vibration = std::fabs(m_crash);
            m_shift = m_revPush = 0;
            return 0;
        }
        m_since += dt;
        m_slip = follow(m_slip, m_slipTarget, dt, 0.06f);
        m_lat = follow(m_lat, m_latTarget, dt, 0.15f);
        m_light = follow(m_light, std::min(0.8f, m_lightTarget * m_c.traction), dt, 0.1f);
        m_hold = follow(m_hold, m_holdTarget, dt, 0.05f);
        m_engine = follow(m_engine, m_engineAmp, dt, 0.12f);
        m_limit = follow(m_limit, m_limiter, dt, 0.12f);
        m_rough = follow(m_rough, m_roughTarget * m_c.surface, dt, 0.25f);

        // Rückstellkraft: zur Fahrtrichtung der Vorderräder, aus der Mitte stetig wachsend und mit der Geschwindigkeit schwerer
        // (schon im Stand spürbar; steiler aus der Mitte fühlt sich das Lenkrad starr an); im Drift steht das Gleichgewicht beim Gegenlenken (der Schlupfwinkel), in Kurven
        // wächst sie mit der Querkraft
        const float speedFeel = std::min(1.0f, m_speedN * 1.6f);
        // (höchstens gut die Hälfte des Lenkwegs; dreht sich das Auto, über 50 Grad, zieht nichts mehr zur Seite)
        const float spin = std::clamp((1.4f - std::fabs(m_slip)) / 0.5f, 0.0f, 1.0f);
        const float counter = std::clamp(m_slip / 0.6f, -0.6f, 0.6f) * spin * m_c.slip;
        float force = std::tanh((counter - m_steer) * (2.0f + 2.0f * speedFeel)) * (0.25f + 0.45f * speedFeel) * m_c.aligning;
        force += -std::clamp(m_lat * 0.12f, -0.3f, 0.3f) * m_c.cornering * (m_steer * m_lat > 0 ? 1.0f : 0.5f);
        force *= 1.0f - m_light;

        // Stöße, Schaltschlag, das Kippen des Motors im Stand
        m_revPush = follow(m_revPush, m_revPushTarget, dt, 0.08f);
        force = (force + m_hold) * kLevel + m_shift + m_revPush;
        m_shift *= std::exp(-22.0f * dt);
        float vib = 0;
        for (Jolt &j : m_jolts)
        {
            if (std::fabs(j.amp) < 0.002f)
                continue;
            j.phase += dt * j.hz;
            vib += j.amp * std::sin(j.phase * 2 * kPi);
            j.amp *= std::exp(-j.decay * dt);
        }
        // Motor, Begrenzer, Untergrund, Bremse, durchdrehende Räder
        m_phEngine = std::fmod(m_phEngine + dt * m_engineHz, 1.0);
        m_phLimit = std::fmod(m_phLimit + dt * 40.0, 1.0);
        m_phRough = std::fmod(m_phRough + dt * (10.0 + 14.0 * m_speedN), 1.0); // tief und rund, kein Prasseln
        m_phBrake = std::fmod(m_phBrake + dt * 17.0, 1.0);
        m_phSpin = std::fmod(m_phSpin + dt * 32.0, 1.0);
        vib += m_engine * static_cast<float>(std::sin(m_phEngine * 2 * kPi));
        vib += m_limit * static_cast<float>(std::sin(m_phLimit * 2 * kPi));
        vib += m_rough * static_cast<float>(std::sin(m_phRough * 2 * kPi));
        vib += m_brakeAmp * static_cast<float>(std::sin(m_phBrake * 2 * kPi));
        vib += m_spin * static_cast<float>(std::sin(m_phSpin * 2 * kPi));
        m_vibration = std::min(1.0f, std::fabs(vib) * 3 + std::fabs(m_crash));
        return clamp1((force + vib) * m_c.master) * std::clamp((m_since - 1.0f) / (kSettle - 1.0f), 0.0f, 1.0f);
    }

}
