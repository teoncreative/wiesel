namespace WieselEngine
{
    /// <summary>
    /// Plays a particle effect at the entity's transform. The effect asset
    /// holds the settings; this controls playback and per-entity overrides.
    /// </summary>
    public class ParticleEmitterComponent : Component
    {
        public ParticleEmitterComponent(Entity entity) : base(entity) { }

        /// <summary>Starts emitting, or resumes after a pause.</summary>
        public void Play()
        {
            Internals.ParticleEmitter_Play(entity.ScenePtr, entity.Id);
        }

        /// <summary>Freezes emission and every live particle.</summary>
        public void Pause()
        {
            Internals.ParticleEmitter_Pause(entity.ScenePtr, entity.Id);
        }

        /// <summary>
        /// Stops emitting. Live particles finish their life unless
        /// <paramref name="clear"/> is set.
        /// </summary>
        public void Stop(bool clear = false)
        {
            Internals.ParticleEmitter_Stop(entity.ScenePtr, entity.Id, clear);
        }

        /// <summary>Removes every live particle without changing playback.</summary>
        public void Clear()
        {
            Internals.ParticleEmitter_Clear(entity.ScenePtr, entity.Id);
        }

        /// <summary>Clears and plays from the start.</summary>
        public void Restart()
        {
            Internals.ParticleEmitter_Restart(entity.ScenePtr, entity.Id);
        }

        /// <summary>Emits particles right now through the effect's shape, playing or not.</summary>
        public void Emit(int count)
        {
            if (count <= 0)
            {
                return;
            }
            Internals.ParticleEmitter_Emit(
                entity.ScenePtr, entity.Id, count,
                false, 0.0f, 0.0f, 0.0f, false, 0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        }

        /// <summary>
        /// Emits with overrides. Give a world-space emitter a Position per call
        /// and one entity serves every impact or footfall in the scene.
        /// </summary>
        public void Emit(EmitParams emitParams)
        {
            if (emitParams == null || emitParams.Count <= 0)
            {
                return;
            }
            Vector3f pos = emitParams.Position;
            Vector3f dir = emitParams.Direction;
            Vector3f vel = emitParams.Velocity;
            Vector4f col = emitParams.Color;
            Internals.ParticleEmitter_Emit(
                entity.ScenePtr, entity.Id, emitParams.Count,
                pos != null, pos != null ? pos.X : 0.0f, pos != null ? pos.Y : 0.0f, pos != null ? pos.Z : 0.0f,
                dir != null, dir != null ? dir.X : 0.0f, dir != null ? dir.Y : 1.0f, dir != null ? dir.Z : 0.0f,
                vel != null ? vel.X : 0.0f, vel != null ? vel.Y : 0.0f, vel != null ? vel.Z : 0.0f,
                emitParams.SizeScale, emitParams.SpeedScale, emitParams.LifetimeScale,
                col != null ? col.X : 1.0f, col != null ? col.Y : 1.0f,
                col != null ? col.Z : 1.0f, col != null ? col.W : 1.0f);
        }

        /// <summary>True while the effect is producing new particles.</summary>
        public bool IsEmitting
        {
            get { return Internals.ParticleEmitter_GetIsEmitting(entity.ScenePtr, entity.Id); }
        }

        public bool IsPaused
        {
            get { return Internals.ParticleEmitter_GetIsPaused(entity.ScenePtr, entity.Id); }
        }

        /// <summary>True while it is emitting or any of its particles is still alive.</summary>
        public bool IsAlive
        {
            get { return Internals.ParticleEmitter_GetIsAlive(entity.ScenePtr, entity.Id); }
        }

        /// <summary>Live particles, sub-emitters included.</summary>
        public int ParticleCount
        {
            get { return Internals.ParticleEmitter_GetParticleCount(entity.ScenePtr, entity.Id); }
        }

        /// <summary>The effect asset. Assigning a different one drops the live particles.</summary>
        public ParticleEffect Effect
        {
            get
            {
                ParticleEffect effect = new ParticleEffect();
                effect.Handle = Internals.ParticleEmitter_GetEffect(entity.ScenePtr, entity.Id);
                return effect;
            }
            set
            {
                Internals.ParticleEmitter_SetEffect(entity.ScenePtr, entity.Id,
                                                    value != null ? value.Handle : "");
            }
        }

        public bool PlayOnStart
        {
            get { return Internals.ParticleEmitter_GetPlayOnStart(entity.ScenePtr, entity.Id); }
            set { Internals.ParticleEmitter_SetPlayOnStart(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Multiplies emission rates and burst counts.</summary>
        public float RateScale
        {
            get { return Internals.ParticleEmitter_GetRateScale(entity.ScenePtr, entity.Id); }
            set { Internals.ParticleEmitter_SetRateScale(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Multiplies every particle's color.</summary>
        public Vector4f Tint
        {
            get
            {
                return new Vector4f(
                    Internals.ParticleEmitter_GetTintR(entity.ScenePtr, entity.Id),
                    Internals.ParticleEmitter_GetTintG(entity.ScenePtr, entity.Id),
                    Internals.ParticleEmitter_GetTintB(entity.ScenePtr, entity.Id),
                    Internals.ParticleEmitter_GetTintA(entity.ScenePtr, entity.Id));
            }
            set
            {
                Internals.ParticleEmitter_SetTint(entity.ScenePtr, entity.Id,
                                                  value.X, value.Y, value.Z, value.W);
            }
        }
    }
}
