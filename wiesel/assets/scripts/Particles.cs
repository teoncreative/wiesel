namespace WieselEngine
{
    /// <summary>
    /// Overrides for an explicit emit. Fields left at their defaults fall back
    /// to the effect's own settings.
    /// </summary>
    public class EmitParams
    {
        public int Count = 1;
        /// <summary>World position of the effect's shape. Null uses the emitter's.</summary>
        public Vector3f Position = null;
        /// <summary>World direction the shape's up axis points along. Null keeps the emitter's rotation.</summary>
        public Vector3f Direction = null;
        /// <summary>World velocity added to every emitted particle.</summary>
        public Vector3f Velocity = null;
        public float SizeScale = 1.0f;
        public float SpeedScale = 1.0f;
        public float LifetimeScale = 1.0f;
        /// <summary>Multiplies the start color.</summary>
        public Vector4f Color = null;
    }

    /// <summary>
    /// One-shot particle effects with no entity behind them, the particle
    /// counterpart of <see cref="Audio.PlayAt(AudioClip, Vector3f, AudioBus, float, float, float)"/>.
    /// All one-shots of an effect share one buffer per scene, so firing these
    /// every frame creates and destroys nothing. Effects fired this way always
    /// simulate in world space. A null scene means the active scene.
    /// </summary>
    public static class Particles
    {
        /// <summary>
        /// Plays the effect once at a position: its bursts and emission rate
        /// run for one cycle of its duration, with the shape's up axis along
        /// <paramref name="direction"/>.
        /// </summary>
        public static void PlayAt(ParticleEffect effect, Vector3f position,
                                  Vector3f direction = null, Scene scene = null)
        {
            if (effect == null || !effect.IsValid() || position == null)
            {
                return;
            }
            Vector3f dir = direction ?? Vector3f.Up;
            Internals.Particles_PlayAt(scene != null ? scene.Ptr : 0, effect.Handle,
                                       position.X, position.Y, position.Z,
                                       dir.X, dir.Y, dir.Z);
        }

        /// <summary>
        /// Emits exactly <paramref name="count"/> particles right now, shaped
        /// by the effect and aimed along <paramref name="direction"/>.
        /// </summary>
        public static void EmitAt(ParticleEffect effect, Vector3f position,
                                  Vector3f direction, int count, Scene scene = null)
        {
            EmitParams emitParams = new EmitParams();
            emitParams.Count = count;
            emitParams.Position = position;
            emitParams.Direction = direction;
            EmitAt(effect, emitParams, scene);
        }

        /// <summary>Emits with full control. Position is required.</summary>
        public static void EmitAt(ParticleEffect effect, EmitParams emitParams,
                                  Scene scene = null)
        {
            if (effect == null || !effect.IsValid())
            {
                return;
            }
            if (emitParams == null || emitParams.Position == null || emitParams.Count <= 0)
            {
                return;
            }
            Vector3f dir = emitParams.Direction;
            Vector3f vel = emitParams.Velocity;
            Vector4f col = emitParams.Color;
            Internals.Particles_EmitAt(
                scene != null ? scene.Ptr : 0, effect.Handle, emitParams.Count,
                emitParams.Position.X, emitParams.Position.Y, emitParams.Position.Z,
                dir != null, dir != null ? dir.X : 0.0f, dir != null ? dir.Y : 1.0f, dir != null ? dir.Z : 0.0f,
                vel != null ? vel.X : 0.0f, vel != null ? vel.Y : 0.0f, vel != null ? vel.Z : 0.0f,
                emitParams.SizeScale, emitParams.SpeedScale, emitParams.LifetimeScale,
                col != null ? col.X : 1.0f, col != null ? col.Y : 1.0f,
                col != null ? col.Z : 1.0f, col != null ? col.W : 1.0f);
        }

        /// <summary>
        /// Particles the scene's effects refused since the last
        /// <see cref="ResetDropStats"/> because an effect was at its Max
        /// Particles. Counts emitter components and one-shots alike. If it
        /// keeps growing, raise the effect's budget or emit less.
        /// </summary>
        public static long DroppedParticles(Scene scene = null)
        {
            return Internals.Particles_GetDropCount(scene != null ? scene.Ptr : 0, 0);
        }

        /// <summary>
        /// <see cref="PlayAt"/> calls that were skipped because 256 sequences
        /// of that effect were still running. <see cref="EmitAt(ParticleEffect, EmitParams, Scene)"/>
        /// has no such limit, so prefer it for frequent hits.
        /// </summary>
        public static long DroppedSequences(Scene scene = null)
        {
            return Internals.Particles_GetDropCount(scene != null ? scene.Ptr : 0, 1);
        }

        /// <summary>Sub-emitter triggers skipped because one step produced too many.</summary>
        public static long DroppedEvents(Scene scene = null)
        {
            return Internals.Particles_GetDropCount(scene != null ? scene.Ptr : 0, 2);
        }

        public static void ResetDropStats(Scene scene = null)
        {
            Internals.Particles_ResetDropStats(scene != null ? scene.Ptr : 0);
        }
    }
}
