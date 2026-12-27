using UnityEngine;

namespace Hoechst
{
    [RequireComponent(typeof(Rigidbody))]
    public class DrivingController : MonoBehaviour
    {
        public float acceleration = 18f, reverseAcceleration = 10f, maxSpeed = 28f, steering = 95f, brake = 24f;
        Rigidbody body; float throttle, steer; bool braking;
        public float SpeedKmh => body ? body.velocity.magnitude * 3.6f : 0f;
        void Awake()
        {
            body = GetComponent<Rigidbody>(); body.mass = 1250; body.drag = .16f; body.angularDrag = 2.4f;
            body.centerOfMass = new Vector3(0, -.45f, 0); body.interpolation = RigidbodyInterpolation.Interpolate;
            body.constraints = RigidbodyConstraints.FreezeRotationX | RigidbodyConstraints.FreezeRotationZ;
        }
        void Update()
        {
            float v = Input.GetAxisRaw("Vertical"), h = Input.GetAxisRaw("Horizontal");
            throttle = Mathf.Abs(v) > .05f ? v : 0f; steer = Mathf.Abs(h) > .05f ? h : 0f;
            braking = Input.GetKey(KeyCode.Space) || Input.GetKey(KeyCode.S);
            if (Input.GetKeyDown(KeyCode.R)) ResetCar();
        }
        public void SetThrottle(float value) { throttle = value; }
        public void SetSteer(float value) { steer = value; }
        public void SetBrake(bool value) { braking = value; }
        void FixedUpdate()
        {
            float forwardSpeed = Vector3.Dot(body.velocity, transform.forward);
            if (throttle > 0 && forwardSpeed < maxSpeed) body.AddForce(transform.forward * throttle * acceleration, ForceMode.Acceleration);
            else if (throttle < 0 && forwardSpeed > -8) body.AddForce(transform.forward * throttle * reverseAcceleration, ForceMode.Acceleration);
            if (braking) body.AddForce(-body.velocity.normalized * brake, ForceMode.Acceleration);
            float turn = steer * steering * Mathf.Clamp01(Mathf.Abs(forwardSpeed) / 4f) * Time.fixedDeltaTime;
            if (Mathf.Abs(forwardSpeed) > .4f) body.MoveRotation(body.rotation * Quaternion.Euler(0, turn * Mathf.Sign(forwardSpeed), 0));
            Vector3 local = transform.InverseTransformDirection(body.velocity); local.x *= .985f; body.velocity = transform.TransformDirection(local);
        }
        public void ResetCar()
        {
            body.velocity = Vector3.zero; body.angularVelocity = Vector3.zero;
            transform.position = new Vector3(0, 3, 0); transform.rotation = Quaternion.identity;
        }
    }
}
